// SPDX-License-Identifier: BSD-2-Clause-Patent
// Copyright (c) 2026, UniXNU contributors. All rights reserved.
// Ported from UniXNU/UniXNU@45d3308c932cc32ee3b604900ed4e347a4ba59d1 (PR #381) with
// OPD2515 hardening fixes (RPClient queue scoping & non-mutating clones, atomic hook
// install rollback, non-stale IDSService refresh, safe key persistence, positive Self match).
//
// Owner runtime compatibility dylib for Apple's signed /usr/libexec/rapportd on macOS
// boards without Apple SEP/BAA hardware.
//
// Problem:
//   When primary iCloud & iCloud Keychain are signed in on a board where Apple IDS rejects
//   device registration (com.apple.private.alloy.nearby unregistered / code -3000), same-Apple-ID
//   macOS 27 AirDrop deadlocks:
//     1. AirDropNW.Discovery.Bonjour drops legacy _airdrop._tcp because peers support PIN pairing.
//     2. Same-account RPNWDiscoverySession & BLE Type 16 NearbyInfo return 0 endpoints without IDS.
//     3. RPPairing pre-pairing PairVerify (CUPairingSession labels "RPPairingClient" and
//        "RPPairingDistributedActor-*") matches iCloud-synced SameAccountDevice (RPIdentity type 2)
//        keys, suppressing the 6-digit AirDrop Code (< PairingMode AirDropUsable >) fallback.
//
// Solution (strictly scoped to /usr/libexec/rapportd + unregistered IDS + RPPairing):
//   1. Client & server RPPairing* PairVerify verification skips ONLY SameAccountDevice (type 2)
//      identities (returning kNotFoundErr = -6727) while passing through all paired/ad-hoc/friend
//      identities (Temporary=10, SessionPaired=13, AdHocPairedDevice=15, FriendDevice=6,
//      PairedDevice=8), so unpaired same-Apple-ID peers surface for 6-digit AirDrop Code pairing
//      and paired peers verify normally afterwards.
//   2. Scoped RPPairing RPClient identity queries (dispatchQueue label allowlist:
//      com.apple.rapport.pairingdaemon, com.apple.rapport.RPPairing*,
//      com.apple.rapport.PairingReceiverController) and RPPairing* PairVerify (sessionType 3 & 4)
//      sign handlers consistently substitute ONLY iCloud-synced Self (RPIdentity type 1) Ed25519
//      keys/signatures with a persistent local-only Ed25519 keypair (stored locally with mode 0600,
//      never synced to iCloud Keychain; cloned via NSSecureCoding without mutating caller objects)
//      while preserving TemporarySelf (RPIdentity type 14) untouched. Non-pairing RPClient callers
//      (such as com.apple.rapport.identitySyncService.RPClient, com.apple.rapport.RPDaemonQueue,
//      CLinkCnx-*, or default-queue callers) are left 100% untouched. That way:
//        - Pre-pairing M2 is unknown to same-Apple-ID peers -> -6727 -> surfaces Tablet in AirDrop;
//        - 6-digit AirDrop Code pairing returns the matching local-only public key as AdHocPaired;
//        - All subsequent sends in BOTH directions verify against that saved AdHocPaired key
//          with zero code prompts and zero "Waiting..." stalls.
//   3. CLinkCnx-* (CompanionLink, AirPlay, HomePod — which reads RPIdentityDaemon in-process and
//      uses CLinkCnx-* labels), identitySyncService, PairSetup (sessionType 1/2), iCloud Keychain,
//      non-rapportd processes, and boards with registered com.apple.private.alloy.nearby are 100%
//      untouched.

#import <CoreFoundation/CoreFoundation.h>
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#import <dispatch/dispatch.h>
#import <mach-o/dyld.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <os/lock.h>
#import <os/log.h>

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>

namespace {

constexpr uint32_t kCUPairingSessionTypePairVerifyClient = 3u;
constexpr uint32_t kCUPairingSessionTypePairVerifyServer = 4u;
constexpr int kRPIdentityTypeSelf = 1;
constexpr int kRPIdentityTypeSameAccountDevice = 2;
constexpr int kRPIdentityTypeTemporarySelf = 14;
constexpr NSInteger kNotFoundErrCode = -6727;
constexpr int64_t kIdsRefreshMinIntervalNs = 15LL * NSEC_PER_SEC;

constexpr size_t kEd25519KeyLen = 32;
constexpr size_t kEd25519SigLen = 64;
constexpr size_t kLocalKeyMagicLen = 8;
constexpr size_t kLocalKeyFileLen = kLocalKeyMagicLen + kEd25519KeyLen + kEd25519KeyLen;  // 72
constexpr uint8_t kLocalKeyMagic[kLocalKeyMagicLen] = {'U', 'X', 'A', 'D', 'E', 'D', '2', '5'};
constexpr size_t kMaxObservedTempSelfPKs = 16;
constexpr size_t kMaxObservedSelfPKs = 16;

constexpr char kNearbyIdsServiceName[] = "com.apple.private.alloy.nearby";
// com.apple.rapport is explicitly permitted by /System/Library/Sandbox/Profiles/com.apple.rapportd.sb.
constexpr char kDefaultPrefDomain[] = "com.apple.rapport";
constexpr char kDisablePrefKey[] = "UnixnuAirdropCompatDisabled";
constexpr char kLocalKeyDirName[] = "org.unixnu.airdrop-compat";
constexpr unsigned int kRPIdentityFlagSelf = 0x1u;

#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
using IdsFallbackFactoryFn = id (*)(void);
#endif

using VoidNoArgFn = void (*)(id, SEL);
using IdNoArgFn = id (*)(id, SEL);
using UInt32NoArgFn = uint32_t (*)(id, SEL);
using IntNoArgFn = int (*)(id, SEL);
using BoolNoArgFn = BOOL (*)(id, SEL);
using SetIdFn = void (*)(id, SEL, id);
using SignDataObjFn = NSData *(*)(id, SEL, NSData *, NSError *__autoreleasing *);
using SignDataPtrFn = BOOL (*)(id, SEL, const void *, size_t, uint8_t[64], NSError *__autoreleasing *);
using VerifySigObjFn = BOOL (*)(id, SEL, NSData *, NSData *, NSError *__autoreleasing *);
using VerifySigPtrFn = BOOL (*)(id, SEL, const void *, size_t, const void *, size_t, NSError *__autoreleasing *);
typedef NS_RETURNS_RETAINED id (*InitWithTypeFn)(__attribute__((ns_consumed)) id, SEL, int);
typedef NS_RETURNS_RETAINED id (*IdsInit1Fn)(__attribute__((ns_consumed)) id, SEL, id);
typedef NS_RETURNS_RETAINED id (*IdsInit2IdFn)(__attribute__((ns_consumed)) id, SEL, id, id);
typedef NS_RETURNS_RETAINED id (*IdsInit2BoolFn)(__attribute__((ns_consumed)) id, SEL, id, BOOL);
typedef NS_RETURNS_RETAINED id (*IdsInit3Fn)(__attribute__((ns_consumed)) id, SEL, id, id, BOOL);

using SignDataBlock = NSData * (^)(uint32_t flags, NSData *data, NSError *__autoreleasing *outError);
using VerifySignatureBlock = BOOL (^)(uint32_t flags,
                                      NSData *data,
                                      NSData *signature,
                                      NSError *__autoreleasing *outError);
using GetIdentitiesCompletionBlock = void (^)(NSArray *identities, NSError *error);
using RpClientGetIdentitiesFlagsFn = void (*)(id, SEL, unsigned int, id);
using RpClientGetIdentitiesFn = void (*)(id, SEL, id);

// Stored as std::atomic<IMP> and pre-populated with release ordering BEFORE method_setImplementation
// to eliminate data races, nil-IMP windows, and IMP*/Fn* strict-aliasing UB under -Os.
std::atomic<IMP> g_origCuActivate{nullptr};
std::atomic<IMP> g_origRpVerifySignature{nullptr};
std::atomic<IMP> g_origRpVerifySignaturePtr{nullptr};
std::atomic<IMP> g_origRpSignData{nullptr};
std::atomic<IMP> g_origRpSignDataPtr{nullptr};
std::atomic<IMP> g_origRpEdPKData{nullptr};
std::atomic<IMP> g_origRpSetEdPKData{nullptr};
std::atomic<IMP> g_origRpEdSKData{nullptr};
std::atomic<IMP> g_origRpClientGetIdentitiesFlags{nullptr};
std::atomic<IMP> g_origRpClientGetIdentities{nullptr};
std::atomic<IMP> g_origIdsInit1{nullptr};
std::atomic<IMP> g_origIdsInit2Id{nullptr};
std::atomic<IMP> g_origIdsInit2Bool{nullptr};
std::atomic<IMP> g_origIdsInit3{nullptr};
std::atomic<IMP> g_origIdsInit2Domain{nullptr};

template <typename Fn>
Fn loadOrigFn(const std::atomic<IMP> &slot) {
    return reinterpret_cast<Fn>(slot.load(std::memory_order_acquire));
}

std::atomic<bool> g_hooksInstalled{false};
std::atomic<bool> g_disabledByEnv{false};
std::atomic<bool> g_forceActive{false};
// -1 = uninitialized (lazily derived post-main from !isSepUnavailable()),
//  0 = unregistered (compat active),
//  1 = registered (compat stands down).
std::atomic<int> g_nearbyIdsState{-1};
std::atomic<bool> g_nearbyIdsOverride{false};
std::atomic<int64_t> g_lastIdsRefreshNs{0};
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
std::atomic<IdsFallbackFactoryFn> g_testIdsFallbackFactory{nullptr};
#endif
std::atomic<uint64_t> g_tmpFileSeq{0};

std::atomic<uint32_t> g_sameAccountSuppressedCount{0};
std::atomic<uint32_t> g_serverLocalSignCount{0};
std::atomic<uint32_t> g_serverTempSelfPassthroughCount{0};
std::atomic<uint32_t> g_scopedSessionsCount{0};
std::atomic<uint32_t> g_rpClientSelfSubstitutedCount{0};
std::atomic<uint32_t> g_rpClientLogCount{0};

// Lock order: g_keyInitMutex -> g_keyLock (never reversed; g_keyLock never spans I/O or ObjC calls).
pthread_mutex_t g_keyInitMutex = PTHREAD_MUTEX_INITIALIZER;
os_unfair_lock g_keyLock = OS_UNFAIR_LOCK_INIT;
os_unfair_lock g_idsLock = OS_UNFAIR_LOCK_INIT;
os_unfair_lock g_tempPkLock = OS_UNFAIR_LOCK_INIT;
os_unfair_lock g_selfPkLock = OS_UNFAIR_LOCK_INIT;

uint8_t g_localPKCache[kEd25519KeyLen] = {};
bool g_hasLocalPKCache = false;

uint8_t g_tempSelfPKs[kMaxObservedTempSelfPKs][kEd25519KeyLen] = {};
size_t g_tempSelfPKCount = 0;
size_t g_tempSelfPKNext = 0;

uint8_t g_observedSelfPKs[kMaxObservedSelfPKs][kEd25519KeyLen] = {};
size_t g_observedSelfPKCount = 0;
size_t g_observedSelfPKNext = 0;

struct ScopedUnfairLock {
    os_unfair_lock *lock;
    explicit ScopedUnfairLock(os_unfair_lock &l) : lock(&l) { os_unfair_lock_lock(lock); }
    ~ScopedUnfairLock() { os_unfair_lock_unlock(lock); }
    ScopedUnfairLock(const ScopedUnfairLock &) = delete;
    ScopedUnfairLock &operator=(const ScopedUnfairLock &) = delete;
};

struct ScopedPthreadMutex {
    pthread_mutex_t *mutex;
    explicit ScopedPthreadMutex(pthread_mutex_t &m) : mutex(&m) { pthread_mutex_lock(mutex); }
    ~ScopedPthreadMutex() { pthread_mutex_unlock(mutex); }
    ScopedPthreadMutex(const ScopedPthreadMutex &) = delete;
    ScopedPthreadMutex &operator=(const ScopedPthreadMutex &) = delete;
};

enum class IdsRegistrationState : int {
    Unavailable = -1,
    Unregistered = 0,
    Registered = 1,
};

enum class KeyFileReadStatus : uint8_t {
    Ok = 0,
    NotFound = 1,
    Corrupt = 2,
    UnsafePermissions = 3,
    TransientError = 4,
};

char kWrappedSessionAssocKey = 0;

struct RuntimeObjects {
    __strong id localIdentity = nil;
    __weak id observedNearbyIdsService = nil;
    __strong id fallbackNearbyIdsService = nil;
};

RuntimeObjects &runtimeObjects(void) {
    static RuntimeObjects *objs = nullptr;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        objs = new RuntimeObjects();
    });
    return *objs;
}

enum class ServerSignOutcome : uint8_t {
    None = 0,
    LocalSubstituted = 1,
    TempSelfPassthrough = 2,
    OtherRpIdentity = 3,
};

thread_local uint32_t t_rpPairingVerifyDepth = 0;
thread_local uint32_t t_rpPairingServerSignDepth = 0;
thread_local uint32_t t_internalCryptoDepth = 0;
thread_local uint32_t t_idsInitDepth = 0;
thread_local uint32_t t_rpClientGetDepth = 0;
thread_local ServerSignOutcome t_serverSignOutcome = ServerSignOutcome::None;
thread_local bool t_serverSignLocalSkReturned = false;

struct ScopedVerifyDepth {
    ScopedVerifyDepth() { ++t_rpPairingVerifyDepth; }
    ~ScopedVerifyDepth() { --t_rpPairingVerifyDepth; }
    ScopedVerifyDepth(const ScopedVerifyDepth &) = delete;
    ScopedVerifyDepth &operator=(const ScopedVerifyDepth &) = delete;
};

struct ScopedInternalCrypto {
    ScopedInternalCrypto() { ++t_internalCryptoDepth; }
    ~ScopedInternalCrypto() { --t_internalCryptoDepth; }
    ScopedInternalCrypto(const ScopedInternalCrypto &) = delete;
    ScopedInternalCrypto &operator=(const ScopedInternalCrypto &) = delete;
};

struct ScopedIdsInitDepth {
    ScopedIdsInitDepth() { ++t_idsInitDepth; }
    ~ScopedIdsInitDepth() { --t_idsInitDepth; }
    ScopedIdsInitDepth(const ScopedIdsInitDepth &) = delete;
    ScopedIdsInitDepth &operator=(const ScopedIdsInitDepth &) = delete;
};

struct ScopedRpClientGetDepth {
    ScopedRpClientGetDepth() { ++t_rpClientGetDepth; }
    ~ScopedRpClientGetDepth() { --t_rpClientGetDepth; }
    ScopedRpClientGetDepth(const ScopedRpClientGetDepth &) = delete;
    ScopedRpClientGetDepth &operator=(const ScopedRpClientGetDepth &) = delete;
};

struct ScopedSuspendRpClientGetDepth {
    uint32_t savedDepth = 0;
    ScopedSuspendRpClientGetDepth() : savedDepth(t_rpClientGetDepth) { t_rpClientGetDepth = 0; }
    ~ScopedSuspendRpClientGetDepth() { t_rpClientGetDepth = savedDepth; }
    ScopedSuspendRpClientGetDepth(const ScopedSuspendRpClientGetDepth &) = delete;
    ScopedSuspendRpClientGetDepth &operator=(const ScopedSuspendRpClientGetDepth &) = delete;
};

struct ScopedServerSignScope {
    ServerSignOutcome prevOutcome = ServerSignOutcome::None;
    bool prevLocalSkReturned = false;
    ScopedServerSignScope()
        : prevOutcome(t_serverSignOutcome), prevLocalSkReturned(t_serverSignLocalSkReturned) {
        t_serverSignOutcome = ServerSignOutcome::None;
        t_serverSignLocalSkReturned = false;
        ++t_rpPairingServerSignDepth;
    }
    ~ScopedServerSignScope() {
        --t_rpPairingServerSignDepth;
        t_serverSignOutcome = prevOutcome;
        t_serverSignLocalSkReturned = prevLocalSkReturned;
    }
    ScopedServerSignScope(const ScopedServerSignScope &) = delete;
    ScopedServerSignScope &operator=(const ScopedServerSignScope &) = delete;
};

os_log_t compatLog(void) {
    static os_log_t log = nullptr;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        log = os_log_create("org.unixnu.airdrop-compat", "pairing");
    });
    return log;
}

dispatch_queue_t idsProbeQueue(void) {
    static dispatch_queue_t q = nullptr;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = dispatch_queue_create("org.unixnu.airdrop-compat.ids-probe", DISPATCH_QUEUE_SERIAL);
    });
    return q;
}

void secureZero(void *ptr, size_t len) {
    volatile auto *p = static_cast<volatile uint8_t *>(ptr);
    for (size_t i = 0; i < len; ++i) {
        p[i] = 0;
    }
}

int64_t monotonicNowNs(void) {
    return static_cast<int64_t>(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW));
}

bool isSepUnavailable(void) {
    static bool sepUnavailable = false;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSDictionary *attrs = @{
            (__bridge id)kSecAttrKeyType : (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
            (__bridge id)kSecAttrKeySizeInBits : @256,
            (__bridge id)kSecAttrTokenID : (__bridge id)kSecAttrTokenIDSecureEnclave,
        };
        CFErrorRef cfErr = nullptr;
        SecKeyRef probe = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attrs, &cfErr);
        if (probe) {
            CFRelease(probe);
            sepUnavailable = false;
        } else {
            if (cfErr) {
                CFRelease(cfErr);
            }
            sepUnavailable = true;
        }
    });
    return sepUnavailable;
}

bool isDisabledByPreference(void) {
    CFStringRef domain = nullptr;
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
    const char *domainCStr = getenv("UNIXNU_AIRDROP_COMPAT_PREF_DOMAIN");
    if (domainCStr && domainCStr[0] != '\0') {
        domain = CFStringCreateWithCString(kCFAllocatorDefault, domainCStr, kCFStringEncodingUTF8);
    }
#endif
    if (!domain) {
        domain = CFStringCreateWithCString(kCFAllocatorDefault, kDefaultPrefDomain, kCFStringEncodingUTF8);
    }
    if (!domain) {
        return false;
    }
    CFStringRef key = CFStringCreateWithCString(kCFAllocatorDefault, kDisablePrefKey, kCFStringEncodingUTF8);
    if (!key) {
        CFRelease(domain);
        return false;
    }
    CFPropertyListRef val = CFPreferencesCopyAppValue(key, domain);
    CFRelease(key);
    CFRelease(domain);
    if (!val) {
        return false;
    }
    bool disabled = false;
    if (CFGetTypeID(val) == CFBooleanGetTypeID()) {
        disabled = CFBooleanGetValue(static_cast<CFBooleanRef>(val));
    } else if (CFGetTypeID(val) == CFNumberGetTypeID()) {
        int n = 0;
        if (CFNumberGetValue(static_cast<CFNumberRef>(val), kCFNumberIntType, &n)) {
            disabled = (n != 0);
        }
    }
    CFRelease(val);
    return disabled;
}

IdsRegistrationState evaluateIdsService(id svc) {
    if (!svc) {
        return IdsRegistrationState::Unavailable;
    }
    bool observed = false;
    SEL canSendSel = @selector(canSend);
    if ([svc respondsToSelector:canSendSel]) {
        observed = true;
        if (reinterpret_cast<BoolNoArgFn>(objc_msgSend)(svc, canSendSel)) {
            return IdsRegistrationState::Registered;
        }
    }
    SEL devicesSel = @selector(devices);
    if ([svc respondsToSelector:devicesSel]) {
        id devs = reinterpret_cast<IdNoArgFn>(objc_msgSend)(svc, devicesSel);
        if ([devs isKindOfClass:[NSArray class]]) {
            observed = true;
            if (static_cast<NSArray *>(devs).count > 0) {
                return IdsRegistrationState::Registered;
            }
        }
    }
    SEL accountsSel = @selector(accounts);
    if ([svc respondsToSelector:accountsSel]) {
        id accs = reinterpret_cast<IdNoArgFn>(objc_msgSend)(svc, accountsSel);
        if ([accs isKindOfClass:[NSSet class]] || [accs isKindOfClass:[NSArray class]]) {
            observed = true;
            SEL isActiveSel = @selector(isActive);
            SEL regStatusSel = @selector(registrationStatus);
            for (id acc in accs) {
                BOOL active = [acc respondsToSelector:isActiveSel]
                                  ? reinterpret_cast<BoolNoArgFn>(objc_msgSend)(acc, isActiveSel)
                                  : NO;
                if (!active) {
                    continue;
                }
                if ([acc respondsToSelector:canSendSel] &&
                    reinterpret_cast<BoolNoArgFn>(objc_msgSend)(acc, canSendSel)) {
                    return IdsRegistrationState::Registered;
                }
                if ([acc respondsToSelector:regStatusSel] &&
                    reinterpret_cast<IntNoArgFn>(objc_msgSend)(acc, regStatusSel) == 5) {
                    return IdsRegistrationState::Registered;
                }
            }
        }
    }
    return observed ? IdsRegistrationState::Unregistered : IdsRegistrationState::Unavailable;
}

id createFallbackNearbyIdsService(void) {
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
    IdsFallbackFactoryFn testFactory = g_testIdsFallbackFactory.load(std::memory_order_acquire);
    if (testFactory) {
        return testFactory();
    }
#endif
    Class idsCls = objc_getClass("IDSService");
    if (!idsCls) {
        (void)dlopen("/System/Library/PrivateFrameworks/IDS.framework/IDS", RTLD_LAZY | RTLD_LOCAL);
        idsCls = objc_getClass("IDSService");
    }
    if (!idsCls || ![idsCls instancesRespondToSelector:@selector(initWithService:)]) {
        return nil;
    }
    NSString *name = [NSString stringWithUTF8String:kNearbyIdsServiceName];
    // Suppress observer re-entry so fallbackNearbyIdsService retains the object cleanly.
    ScopedIdsInitDepth depthGuard;
    IdsInit1Fn origIdsInit1 = loadOrigFn<IdsInit1Fn>(g_origIdsInit1);
    return origIdsInit1
               ? origIdsInit1([idsCls alloc], @selector(initWithService:), name)
               : reinterpret_cast<IdsInit1Fn>(objc_msgSend)([idsCls alloc], @selector(initWithService:), name);
}

void refreshNearbyIdsStateOnProbeQueue(void) {
    if (!g_hooksInstalled.load(std::memory_order_acquire) || g_disabledByEnv.load(std::memory_order_relaxed) ||
        g_nearbyIdsOverride.load(std::memory_order_relaxed) || g_forceActive.load(std::memory_order_relaxed) ||
        isDisabledByPreference()) {
        return;
    }
    RuntimeObjects &objs = runtimeObjects();
    id svc = nil;
    {
        ScopedUnfairLock lock(g_idsLock);
        svc = objs.observedNearbyIdsService;
        if (!svc) {
            svc = objs.fallbackNearbyIdsService;
        }
    }

    if (!svc) {
        id created = createFallbackNearbyIdsService();
        if (created) {
            // Keep both observed and discardExtra outside g_idsLock so ARC never runs
            // -[IDSService dealloc] while holding os_unfair_lock.
            id observed = nil;
            id discardExtra = nil;
            {
                ScopedUnfairLock lock(g_idsLock);
                observed = objs.observedNearbyIdsService;
                if (!observed && !objs.fallbackNearbyIdsService) {
                    objs.fallbackNearbyIdsService = created;
                    svc = created;
                } else {
                    discardExtra = created;
                    svc = observed ?: objs.fallbackNearbyIdsService;
                }
            }
            (void)observed;
            observed = nil;
            (void)discardExtra;
            discardExtra = nil;
        }
    }
    if (!svc) {
        return;
    }
    IdsRegistrationState eval = evaluateIdsService(svc);
    if (eval == IdsRegistrationState::Unavailable) {
        return;
    }
    if (g_nearbyIdsOverride.load(std::memory_order_relaxed) || g_forceActive.load(std::memory_order_relaxed)) {
        return;
    }
    int reg = (eval == IdsRegistrationState::Registered) ? 1 : 0;
    int old = g_nearbyIdsState.exchange(reg, std::memory_order_acq_rel);
    if (old != reg) {
        os_log_info(compatLog(), "IDS %{public}s registration state changed: registered=%{public}s",
                    kNearbyIdsServiceName, reg ? "YES" : "NO");
    }
}

void refreshNearbyIdsStateAsync(bool forceNow) {
    if (!g_hooksInstalled.load(std::memory_order_acquire) || g_disabledByEnv.load(std::memory_order_relaxed) ||
        g_nearbyIdsOverride.load(std::memory_order_relaxed) || g_forceActive.load(std::memory_order_relaxed) ||
        isDisabledByPreference()) {
        return;
    }
    int64_t now = monotonicNowNs();
    if (forceNow) {
        g_lastIdsRefreshNs.store(now, std::memory_order_relaxed);
    } else {
        int64_t prev = g_lastIdsRefreshNs.load(std::memory_order_relaxed);
        if (prev != 0 && now >= prev && (now - prev) < kIdsRefreshMinIntervalNs) {
            return;
        }
        if (!g_lastIdsRefreshNs.compare_exchange_strong(prev, now, std::memory_order_relaxed)) {
            return;
        }
    }
    dispatch_async(idsProbeQueue(), ^{
        @autoreleasepool {
            refreshNearbyIdsStateOnProbeQueue();
        }
    });
}

void observeIdsService(id svc, id serviceArg) {
    if (!svc) {
        return;
    }
    NSString *svcName = nil;
    if ([serviceArg isKindOfClass:[NSString class]]) {
        svcName = static_cast<NSString *>(serviceArg);
    } else if ([svc respondsToSelector:@selector(serviceIdentifier)]) {
        id sid = reinterpret_cast<IdNoArgFn>(objc_msgSend)(svc, @selector(serviceIdentifier));
        if ([sid isKindOfClass:[NSString class]]) {
            svcName = static_cast<NSString *>(sid);
        }
    }
    if (!svcName || ![svcName isEqualToString:@(kNearbyIdsServiceName)]) {
        return;
    }
    RuntimeObjects &objs = runtimeObjects();
    id oldFallback = nil;
    {
        ScopedUnfairLock lock(g_idsLock);
        objs.observedNearbyIdsService = svc;
        oldFallback = objs.fallbackNearbyIdsService;
        objs.fallbackNearbyIdsService = nil;
    }
    // Release any previous fallback IDSService outside g_idsLock.
    (void)oldFallback;
    oldFallback = nil;
    refreshNearbyIdsStateAsync(true);
}

id swizzled_idsInit1(__attribute__((ns_consumed)) id self, SEL _cmd, id service) NS_RETURNS_RETAINED {
    IdsInit1Fn orig = loadOrigFn<IdsInit1Fn>(g_origIdsInit1);
    id res = nil;
    {
        ScopedIdsInitDepth depthGuard;
        res = orig ? orig(self, _cmd, service) : nil;
    }
    if (t_idsInitDepth == 0) {
        observeIdsService(res, service);
    }
    return res;
}

id swizzled_idsInit2Id(__attribute__((ns_consumed)) id self, SEL _cmd, id service, id commands) NS_RETURNS_RETAINED {
    IdsInit2IdFn orig = loadOrigFn<IdsInit2IdFn>(g_origIdsInit2Id);
    id res = nil;
    {
        ScopedIdsInitDepth depthGuard;
        res = orig ? orig(self, _cmd, service, commands) : nil;
    }
    if (t_idsInitDepth == 0) {
        observeIdsService(res, service);
    }
    return res;
}

id swizzled_idsInit2Bool(__attribute__((ns_consumed)) id self, SEL _cmd, id service, BOOL manual) NS_RETURNS_RETAINED {
    IdsInit2BoolFn orig = loadOrigFn<IdsInit2BoolFn>(g_origIdsInit2Bool);
    id res = nil;
    {
        ScopedIdsInitDepth depthGuard;
        res = orig ? orig(self, _cmd, service, manual) : nil;
    }
    if (t_idsInitDepth == 0) {
        observeIdsService(res, service);
    }
    return res;
}

id swizzled_idsInit3(__attribute__((ns_consumed)) id self,
                     SEL _cmd,
                     id service,
                     id commands,
                     BOOL manual) NS_RETURNS_RETAINED {
    IdsInit3Fn orig = loadOrigFn<IdsInit3Fn>(g_origIdsInit3);
    id res = nil;
    {
        ScopedIdsInitDepth depthGuard;
        res = orig ? orig(self, _cmd, service, commands, manual) : nil;
    }
    if (t_idsInitDepth == 0) {
        observeIdsService(res, service);
    }
    return res;
}

id swizzled_idsInit2Domain(__attribute__((ns_consumed)) id self,
                           SEL _cmd,
                           id service,
                           id serviceDomain) NS_RETURNS_RETAINED {
    IdsInit2IdFn orig = loadOrigFn<IdsInit2IdFn>(g_origIdsInit2Domain);
    id res = nil;
    {
        ScopedIdsInitDepth depthGuard;
        res = orig ? orig(self, _cmd, service, serviceDomain) : nil;
    }
    if (t_idsInitDepth == 0) {
        observeIdsService(res, service);
    }
    return res;
}

bool isAirdropCompatActive(void) {
    if (!g_hooksInstalled.load(std::memory_order_acquire)) {
        return false;
    }
    if (g_disabledByEnv.load(std::memory_order_relaxed)) {
        return false;
    }
    if (isDisabledByPreference()) {
        return false;
    }
    int state = g_nearbyIdsState.load(std::memory_order_acquire);
    if (state < 0) {
        // Lazy post-main initialization (never runs inside +load):
        //   - SEP-absent board (UniXNU): assume unregistered (0) until IDS proves otherwise.
        //   - SEP-present Mac: assume registered (1, stand down) until IDS proves otherwise.
        int initial = isSepUnavailable() ? 0 : 1;
        if (g_nearbyIdsState.compare_exchange_strong(state, initial, std::memory_order_acq_rel)) {
            state = initial;
        }
    }
    return state == 0;
}

NSError *makeNotFoundError(void) {
    return [NSError errorWithDomain:NSOSStatusErrorDomain code:kNotFoundErrCode userInfo:nil];
}

template <size_t Capacity>
void recordObservedPKInRing(NSData *pk,
                            os_unfair_lock &lock,
                            uint8_t (&ring)[Capacity][kEd25519KeyLen],
                            size_t &count,
                            size_t &next) {
    if (!pk || ![pk isKindOfClass:[NSData class]] || pk.length != kEd25519KeyLen || !pk.bytes) {
        return;
    }
    const auto *bytes = static_cast<const uint8_t *>(pk.bytes);
    ScopedUnfairLock guard(lock);
    for (size_t i = 0; i < count; ++i) {
        if (memcmp(ring[i], bytes, kEd25519KeyLen) == 0) {
            return;
        }
    }
    memcpy(ring[next], bytes, kEd25519KeyLen);
    next = (next + 1) % Capacity;
    if (count < Capacity) {
        ++count;
    }
}

void recordObservedTempSelfPK(NSData *pk) {
    recordObservedPKInRing(pk, g_tempPkLock, g_tempSelfPKs, g_tempSelfPKCount, g_tempSelfPKNext);
}

bool isCachedLocalPublicKey(NSData *pk) {
    if (!pk || ![pk isKindOfClass:[NSData class]] || pk.length != kEd25519KeyLen) {
        return false;
    }
    const void *bytes = pk.bytes;
    if (!bytes) {
        return false;
    }
    ScopedUnfairLock guard(g_keyLock);
    return g_hasLocalPKCache && memcmp(g_localPKCache, bytes, kEd25519KeyLen) == 0;
}

void recordObservedSelfPK(NSData *pk) {
    if (!pk || isCachedLocalPublicKey(pk)) {
        return;
    }
    recordObservedPKInRing(pk, g_selfPkLock, g_observedSelfPKs, g_observedSelfPKCount, g_observedSelfPKNext);
}

template <size_t Capacity>
bool signatureMatchesObservedPKRing(NSData *sig,
                                    NSData *data,
                                    os_unfair_lock &lock,
                                    const uint8_t (&ring)[Capacity][kEd25519KeyLen],
                                    const size_t &ringCount,
                                    int probeIdentityType) {
    if (!sig || !data || sig.length != kEd25519SigLen || data.length == 0) {
        return false;
    }
    uint8_t snapshot[Capacity][kEd25519KeyLen];
    size_t count = 0;
    {
        ScopedUnfairLock guard(lock);
        count = ringCount;
        if (count > 0) {
            memcpy(snapshot, ring, count * kEd25519KeyLen);
        }
    }
    if (count == 0) {
        return false;
    }
    Class rpIdCls = objc_getClass("RPIdentity");
    if (!rpIdCls) {
        return false;
    }
    ScopedInternalCrypto internalGuard;
    for (size_t i = 0; i < count; ++i) {
        NSData *pk = [NSData dataWithBytes:snapshot[i] length:kEd25519KeyLen];
        id probeId = reinterpret_cast<InitWithTypeFn>(objc_msgSend)([rpIdCls alloc], @selector(initWithType:),
                                                                    probeIdentityType);
        if (!probeId) {
            continue;
        }
        reinterpret_cast<SetIdFn>(objc_msgSend)(probeId, @selector(setEdPKData:), pk);
        NSError *err = nil;
        VerifySigObjFn origVerify = loadOrigFn<VerifySigObjFn>(g_origRpVerifySignature);
        BOOL ok = origVerify
                      ? origVerify(probeId, @selector(verifySignature:data:error:), sig, data, &err)
                      : reinterpret_cast<VerifySigObjFn>(objc_msgSend)(
                            probeId, @selector(verifySignature:data:error:), sig, data, &err);
        if (ok) {
            return true;
        }
    }
    return false;
}

bool signatureMatchesObservedTempSelf(NSData *sig, NSData *data) {
    return signatureMatchesObservedPKRing(sig, data, g_tempPkLock, g_tempSelfPKs, g_tempSelfPKCount,
                                          kRPIdentityTypeTemporarySelf);
}

bool signatureMatchesObservedSelf(NSData *sig, NSData *data) {
    return signatureMatchesObservedPKRing(sig, data, g_selfPkLock, g_observedSelfPKs, g_observedSelfPKCount,
                                          kRPIdentityTypeSelf);
}

bool signatureMatchesLocalIdentity(NSData *sig, NSData *data) {
    if (!sig || !data || sig.length != kEd25519SigLen || data.length == 0) {
        return false;
    }
    uint8_t localPK[kEd25519KeyLen];
    bool hasPK = false;
    {
        ScopedUnfairLock guard(g_keyLock);
        if (g_hasLocalPKCache) {
            memcpy(localPK, g_localPKCache, kEd25519KeyLen);
            hasPK = true;
        }
    }
    if (!hasPK) {
        return false;
    }
    Class rpIdCls = objc_getClass("RPIdentity");
    if (!rpIdCls) {
        return false;
    }
    ScopedInternalCrypto internalGuard;
    NSData *pk = [NSData dataWithBytes:localPK length:kEd25519KeyLen];
    id probeId = reinterpret_cast<InitWithTypeFn>(objc_msgSend)([rpIdCls alloc], @selector(initWithType:),
                                                                kRPIdentityTypeSelf);
    if (!probeId) {
        return false;
    }
    reinterpret_cast<SetIdFn>(objc_msgSend)(probeId, @selector(setEdPKData:), pk);
    NSError *err = nil;
    VerifySigObjFn origVerify = loadOrigFn<VerifySigObjFn>(g_origRpVerifySignature);
    return origVerify
               ? origVerify(probeId, @selector(verifySignature:data:error:), sig, data, &err)
               : reinterpret_cast<VerifySigObjFn>(objc_msgSend)(
                     probeId, @selector(verifySignature:data:error:), sig, data, &err);
}

NSString *resolveLocalKeyPath(void) {
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
    const char *envPath = getenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH");
    if (envPath && envPath[0] != '\0') {
        return [NSString stringWithUTF8String:envPath];
    }
#endif
    NSArray<NSString *> *caches = NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES);
    NSString *base = caches.firstObject;
    if (!base || base.length == 0) {
        return nil;
    }
    return [[base stringByAppendingPathComponent:@(kLocalKeyDirName)]
        stringByAppendingPathComponent:@"ed25519-key.bin"];
}

bool writeAllFd(int fd, const uint8_t *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        off += static_cast<size_t>(n);
    }
    return true;
}

KeyFileReadStatus readExactKeyFile(NSString *path, uint8_t *outBuf, size_t expectedLen) {
    if (!path || path.length == 0) {
        return KeyFileReadStatus::NotFound;
    }
    NSString *parent = [path stringByDeletingLastPathComponent];
    NSString *baseName = [path lastPathComponent];
    if (!parent || parent.length == 0 || !baseName || baseName.length == 0 || [baseName isEqualToString:@"."] ||
        [baseName isEqualToString:@".."] || [baseName containsString:@"/"]) {
        return KeyFileReadStatus::TransientError;
    }
    const char *parentFS = parent.fileSystemRepresentation;
    const char *fileName = baseName.fileSystemRepresentation;
    if (!parentFS || !fileName || fileName[0] == '\0') {
        return KeyFileReadStatus::TransientError;
    }
    int dirfd = open(parentFS, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dirfd < 0) {
        return (errno == ENOENT) ? KeyFileReadStatus::NotFound : KeyFileReadStatus::TransientError;
    }
    struct stat parentSt;
    if (fstat(dirfd, &parentSt) != 0 || !S_ISDIR(parentSt.st_mode)) {
        close(dirfd);
        return KeyFileReadStatus::TransientError;
    }
    if (parentSt.st_uid != geteuid()) {
        close(dirfd);
        return KeyFileReadStatus::UnsafePermissions;
    }
    int fd = openat(dirfd, fileName, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    close(dirfd);
    if (fd < 0) {
        return (errno == ENOENT) ? KeyFileReadStatus::NotFound : KeyFileReadStatus::TransientError;
    }
    struct stat st;
    if (fstat(fd, &st) != 0) {
        close(fd);
        return KeyFileReadStatus::TransientError;
    }
    if (!S_ISREG(st.st_mode)) {
        close(fd);
        return KeyFileReadStatus::TransientError;
    }
    if (st.st_uid != geteuid() || (st.st_mode & 0077) != 0) {
        close(fd);
        return KeyFileReadStatus::UnsafePermissions;
    }
    if (st.st_size < 0 || static_cast<size_t>(st.st_size) != expectedLen) {
        close(fd);
        return KeyFileReadStatus::Corrupt;
    }
    size_t off = 0;
    while (off < expectedLen) {
        ssize_t n = read(fd, outBuf + off, expectedLen - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            return KeyFileReadStatus::TransientError;
        }
        if (n == 0) {
            close(fd);
            return KeyFileReadStatus::Corrupt;
        }
        off += static_cast<size_t>(n);
    }
    close(fd);
    return KeyFileReadStatus::Ok;
}

bool persistLocalKeyFile(NSString *path, const uint8_t *blob, size_t len) {
    if (!path || path.length == 0 || !blob || len != kLocalKeyFileLen) {
        return false;
    }
    NSString *parent = [path stringByDeletingLastPathComponent];
    NSString *baseName = [path lastPathComponent];
    if (!parent || parent.length == 0 || !baseName || baseName.length == 0 || [baseName isEqualToString:@"."] ||
        [baseName isEqualToString:@".."] || [baseName containsString:@"/"]) {
        return false;
    }
    const char *parentFS = parent.fileSystemRepresentation;
    const char *dstName = baseName.fileSystemRepresentation;
    if (!parentFS || !dstName || dstName[0] == '\0') {
        return false;
    }
    bool createdParent = false;
    struct stat preSt;
    if (lstat(parentFS, &preSt) != 0) {
        if (errno != ENOENT) {
            return false;
        }
        NSError *dirErr = nil;
        BOOL dirOk = [[NSFileManager defaultManager]
                   createDirectoryAtPath:parent
             withIntermediateDirectories:YES
                              attributes:@{NSFilePosixPermissions : @(0700)}
                                   error:&dirErr];
        if (!dirOk) {
            return false;
        }
        createdParent = true;
    }
    int dirfd = open(parentFS, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dirfd < 0) {
        return false;
    }
    struct stat parentSt;
    if (fstat(dirfd, &parentSt) != 0 || !S_ISDIR(parentSt.st_mode) || parentSt.st_uid != geteuid()) {
        close(dirfd);
        return false;
    }
    bool isDedicatedDir = createdParent || [[parent lastPathComponent] isEqualToString:@(kLocalKeyDirName)];
    if ((parentSt.st_mode & 0077) != 0 && (parentSt.st_mode & S_ISVTX) == 0) {
        if (isDedicatedDir) {
            if (fchmod(dirfd, 0700) != 0) {
                close(dirfd);
                return false;
            }
        } else if ((parentSt.st_mode & 0022) != 0) {
            // Never mutate an unrelated pre-existing directory; refuse if group/world-writable.
            close(dirfd);
            return false;
        }
    }
    uint64_t seq = g_tmpFileSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    NSString *tmpNameObj = [NSString stringWithFormat:@"%@.tmp.%d.%llu", baseName, static_cast<int>(getpid()),
                                                      static_cast<unsigned long long>(seq)];
    const char *tmpName = tmpNameObj.fileSystemRepresentation;
    if (!tmpName || tmpName[0] == '\0') {
        close(dirfd);
        return false;
    }
    int fd = openat(dirfd, tmpName, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        close(dirfd);
        return false;
    }
    bool ok = (fchmod(fd, 0600) == 0) && writeAllFd(fd, blob, len) && (fsync(fd) == 0);
    if (close(fd) != 0) {
        ok = false;
    }
    if (!ok) {
        (void)unlinkat(dirfd, tmpName, 0);
        close(dirfd);
        return false;
    }
    if (renameat(dirfd, tmpName, dirfd, dstName) != 0) {
        (void)unlinkat(dirfd, tmpName, 0);
        close(dirfd);
        return false;
    }
    (void)fsync(dirfd);
    close(dirfd);
    return true;
}

id buildAndVerifyRpIdentity(NSData *pk, NSData *sk) {
    if (!pk || !sk || pk.length != kEd25519KeyLen || sk.length != kEd25519KeyLen) {
        return nil;
    }
    Class rpIdCls = objc_getClass("RPIdentity");
    if (!rpIdCls) {
        (void)dlopen("/System/Library/PrivateFrameworks/Rapport.framework/Rapport", RTLD_LAZY | RTLD_LOCAL);
        rpIdCls = objc_getClass("RPIdentity");
    }
    if (!rpIdCls) {
        return nil;
    }
    ScopedInternalCrypto internalGuard;
    id ident = reinterpret_cast<InitWithTypeFn>(objc_msgSend)([rpIdCls alloc], @selector(initWithType:),
                                                              kRPIdentityTypeTemporarySelf);
    if (!ident) {
        return nil;
    }
    reinterpret_cast<SetIdFn>(objc_msgSend)(ident, @selector(setEdPKData:), pk);
    reinterpret_cast<SetIdFn>(objc_msgSend)(ident, @selector(setEdSKData:), sk);

    // Self-check that this keypair signs and verifies cleanly before trusting a persisted key file.
    static const uint8_t kProbeMsg[16] = {
        'U', 'X', 'A', 'D', 'S', 'E', 'L', 'F', 'T', 'E', 'S', 'T', '0', '0', '0', '1',
    };
    NSData *probe = [NSData dataWithBytes:kProbeMsg length:sizeof(kProbeMsg)];
    NSError *err = nil;
    SignDataObjFn origSign = loadOrigFn<SignDataObjFn>(g_origRpSignData);
    NSData *sig = origSign
                      ? origSign(ident, @selector(signData:error:), probe, &err)
                      : reinterpret_cast<SignDataObjFn>(objc_msgSend)(ident, @selector(signData:error:), probe, &err);
    if (!sig || sig.length != kEd25519SigLen) {
        return nil;
    }
    err = nil;
    VerifySigObjFn origVerify = loadOrigFn<VerifySigObjFn>(g_origRpVerifySignature);
    BOOL ok = origVerify
                  ? origVerify(ident, @selector(verifySignature:data:error:), sig, probe, &err)
                  : reinterpret_cast<VerifySigObjFn>(objc_msgSend)(ident, @selector(verifySignature:data:error:), sig,
                                                                   probe, &err);
    return ok ? ident : nil;
}

id loadOrCreateLocalIdentityUnlocked(NSData *__autoreleasing *outPk) {
    NSString *keyPath = resolveLocalKeyPath();
    bool allowPersist = true;
    if (keyPath && keyPath.length > 0) {
        uint8_t fileBuf[kLocalKeyFileLen];
        KeyFileReadStatus readStatus = readExactKeyFile(keyPath, fileBuf, sizeof(fileBuf));
        if (readStatus == KeyFileReadStatus::Ok) {
            if (memcmp(fileBuf, kLocalKeyMagic, kLocalKeyMagicLen) == 0) {
                NSData *pk = [NSData dataWithBytes:fileBuf + kLocalKeyMagicLen length:kEd25519KeyLen];
                NSData *sk = [NSData dataWithBytes:fileBuf + kLocalKeyMagicLen + kEd25519KeyLen length:kEd25519KeyLen];
                secureZero(fileBuf, sizeof(fileBuf));
                id loaded = buildAndVerifyRpIdentity(pk, sk);
                if (loaded) {
                    if (outPk) {
                        *outPk = pk;
                    }
                    os_log(compatLog(), "loaded persistent local-only AirDrop Ed25519 identity");
                    return loaded;
                }
            } else {
                secureZero(fileBuf, sizeof(fileBuf));
            }
            // Regular user-owned 0600 file with invalid magic or self-test failure: allow regeneration.
            allowPersist = true;
        } else if (readStatus == KeyFileReadStatus::NotFound || readStatus == KeyFileReadStatus::Corrupt) {
            secureZero(fileBuf, sizeof(fileBuf));
            allowPersist = true;
        } else {
            secureZero(fileBuf, sizeof(fileBuf));
            // Preserve the existing file on disk across transient errors (EACCES/EIO/EMFILE) or unsafe
            // permissions/ownership; fall back to an ephemeral in-memory identity for this process.
            allowPersist = false;
            os_log_error(compatLog(),
                         "refusing to trust or overwrite local AirDrop key file (status=%{public}u); "
                         "using ephemeral in-memory identity",
                         static_cast<unsigned>(readStatus));
        }
    }

    Class cuIdCls = objc_getClass("CUPairingIdentity");
    if (!cuIdCls) {
        (void)dlopen("/System/Library/PrivateFrameworks/CoreUtils.framework/CoreUtils", RTLD_LAZY | RTLD_LOCAL);
        cuIdCls = objc_getClass("CUPairingIdentity");
    }
    if (!cuIdCls) {
        os_log_error(compatLog(), "CUPairingIdentity unavailable for local Ed25519 keygen");
        return nil;
    }
    id cuId = [[cuIdCls alloc] init];
    if (!cuId || ![cuId respondsToSelector:@selector(setRandomKeyPair)]) {
        return nil;
    }
    reinterpret_cast<VoidNoArgFn>(objc_msgSend)(cuId, @selector(setRandomKeyPair));
    NSData *pk = reinterpret_cast<IdNoArgFn>(objc_msgSend)(cuId, @selector(publicKey));
    NSData *sk = reinterpret_cast<IdNoArgFn>(objc_msgSend)(cuId, @selector(secretKey));
    if (![pk isKindOfClass:[NSData class]] || ![sk isKindOfClass:[NSData class]] || pk.length != kEd25519KeyLen ||
        sk.length != kEd25519KeyLen) {
        os_log_error(compatLog(), "CUPairingIdentity setRandomKeyPair returned invalid Ed25519 key lengths");
        return nil;
    }

    id created = buildAndVerifyRpIdentity(pk, sk);
    if (!created) {
        os_log_error(compatLog(), "RPIdentity self-test failed for newly generated local Ed25519 keypair");
        return nil;
    }

    if (allowPersist && keyPath && keyPath.length > 0) {
        uint8_t fileBuf[kLocalKeyFileLen];
        memcpy(fileBuf, kLocalKeyMagic, kLocalKeyMagicLen);
        memcpy(fileBuf + kLocalKeyMagicLen, pk.bytes, kEd25519KeyLen);
        memcpy(fileBuf + kLocalKeyMagicLen + kEd25519KeyLen, sk.bytes, kEd25519KeyLen);
        bool saved = persistLocalKeyFile(keyPath, fileBuf, sizeof(fileBuf));
        secureZero(fileBuf, sizeof(fileBuf));
        if (saved) {
            os_log(compatLog(), "generated and persisted local-only AirDrop Ed25519 identity");
        } else {
            os_log(compatLog(), "generated in-memory local-only AirDrop Ed25519 identity (persist skipped)");
        }
    }

    if (outPk) {
        *outPk = pk;
    }
    return created;
}

id getLocalSigningIdentity(void) {
    RuntimeObjects &objs = runtimeObjects();
    {
        ScopedUnfairLock lock(g_keyLock);
        if (objs.localIdentity) {
            return objs.localIdentity;
        }
    }
    // Serialize slow disk I/O, fsync, and keygen outside os_unfair_lock.
    ScopedPthreadMutex initGuard(g_keyInitMutex);
    {
        ScopedUnfairLock lock(g_keyLock);
        if (objs.localIdentity) {
            return objs.localIdentity;
        }
    }
    NSData *loadedPk = nil;
    id ident = loadOrCreateLocalIdentityUnlocked(&loadedPk);
    if (!ident) {
        return nil;
    }
    uint8_t pkBytes[kEd25519KeyLen] = {};
    bool havePkBytes = false;
    if (loadedPk && loadedPk.length == kEd25519KeyLen && loadedPk.bytes) {
        memcpy(pkBytes, loadedPk.bytes, kEd25519KeyLen);
        havePkBytes = true;
    }
    {
        ScopedUnfairLock lock(g_keyLock);
        if (!objs.localIdentity) {
            objs.localIdentity = ident;
            if (havePkBytes) {
                memcpy(g_localPKCache, pkBytes, kEd25519KeyLen);
                g_hasLocalPKCache = true;
            }
        }
        return objs.localIdentity;
    }
}

NSData *signWithLocalIdentity(NSData *data, NSError *__autoreleasing *outError) {
    id ident = getLocalSigningIdentity();
    if (!ident) {
        if (outError) {
            *outError = [NSError errorWithDomain:@"org.unixnu.airdrop-compat" code:1 userInfo:nil];
        }
        return nil;
    }
    ScopedInternalCrypto internalGuard;
    SignDataObjFn origSign = loadOrigFn<SignDataObjFn>(g_origRpSignData);
    return origSign
               ? origSign(ident, @selector(signData:error:), data, outError)
               : reinterpret_cast<SignDataObjFn>(objc_msgSend)(ident, @selector(signData:error:), data, outError);
}

BOOL signPtrWithLocalIdentity(const void *dataPtr,
                              size_t dataLen,
                              uint8_t sigOut[64],
                              NSError *__autoreleasing *outError) {
    id ident = getLocalSigningIdentity();
    if (!ident) {
        if (outError) {
            *outError = [NSError errorWithDomain:@"org.unixnu.airdrop-compat" code:1 userInfo:nil];
        }
        return NO;
    }
    ScopedInternalCrypto internalGuard;
    SignDataPtrFn origSignPtr = loadOrigFn<SignDataPtrFn>(g_origRpSignDataPtr);
    return origSignPtr
               ? origSignPtr(ident, @selector(signDataPtr:dataLen:signatureBytes:error:), dataPtr, dataLen,
                             sigOut, outError)
               : reinterpret_cast<SignDataPtrFn>(objc_msgSend)(
                     ident, @selector(signDataPtr:dataLen:signatureBytes:error:), dataPtr, dataLen, sigOut, outError);
}

void noteServerLocalSign(void) {
    uint32_t count = g_serverLocalSignCount.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count == 1) {
        os_log(compatLog(),
               "substituted RPPairing PairVerify Self (type 1) signature with persistent local Ed25519");
    }
}

int getRpIdentityType(id rpIdentity) {
    if (!rpIdentity) {
        return 0;
    }
    return reinterpret_cast<IntNoArgFn>(objc_msgSend)(rpIdentity, @selector(type));
}

bool isScopedRpClientQueueLabel(const char *label) {
    if (!label || label[0] == '\0') {
        return false;
    }
    return strcmp(label, "com.apple.rapport.pairingdaemon") == 0 ||
           strncmp(label, "com.apple.rapport.RPPairing", sizeof("com.apple.rapport.RPPairing") - 1) == 0 ||
           strcmp(label, "com.apple.rapport.PairingReceiverController") == 0;
}

bool shouldScopeRpClientQuery(id rpClient, unsigned int flags, bool hasFlags) {
    if (!rpClient) {
        return false;
    }
    if (hasFlags && flags != 0u && (flags & kRPIdentityFlagSelf) == 0u) {
        return false;
    }
    if (![rpClient respondsToSelector:@selector(dispatchQueue)]) {
        return false;
    }
    id qObj = reinterpret_cast<IdNoArgFn>(objc_msgSend)(rpClient, @selector(dispatchQueue));
    if (!qObj) {
        return false;
    }
    const char *label = dispatch_queue_get_label(static_cast<dispatch_queue_t>(qObj));
    return isScopedRpClientQueueLabel(label);
}

id cloneRpIdentity(id ident) {
    if (!ident) {
        return nil;
    }
    // Use classForKeyedArchiver / classForCoder / class (NOT object_getClass) so KVO-observed
    // or dynamically isa-swizzled RPIdentity subclasses unarchive cleanly.
    Class cls = [ident respondsToSelector:@selector(classForKeyedArchiver)]
                    ? reinterpret_cast<Class (*)(id, SEL)>(objc_msgSend)(ident, @selector(classForKeyedArchiver))
                    : Nil;
    if (!cls && [ident respondsToSelector:@selector(classForCoder)]) {
        cls = reinterpret_cast<Class (*)(id, SEL)>(objc_msgSend)(ident, @selector(classForCoder));
    }
    if (!cls) {
        cls = [ident class];
    }
    if (!cls || ![cls conformsToProtocol:@protocol(NSSecureCoding)]) {
        return nil;
    }
    NSError *err = nil;
    NSData *archived = [NSKeyedArchiver archivedDataWithRootObject:ident requiringSecureCoding:YES error:&err];
    if (!archived || err) {
        return nil;
    }
    err = nil;
    id copy = [NSKeyedUnarchiver unarchivedObjectOfClass:cls fromData:archived error:&err];
    return (!err && copy) ? copy : nil;
}

NSArray *rewriteRpClientIdentities(NSArray *identities, unsigned int flags, bool hasFlags) {
    if (!isAirdropCompatActive() || !identities || ![identities isKindOfClass:[NSArray class]] ||
        identities.count == 0) {
        return identities;
    }
    Class rpIdCls = objc_getClass("RPIdentity");
    if (!rpIdCls) {
        return identities;
    }
    IdNoArgFn origEdPK = loadOrigFn<IdNoArgFn>(g_origRpEdPKData);
    SetIdFn origSetEdPK = loadOrigFn<SetIdFn>(g_origRpSetEdPKData);
    IdNoArgFn origEdSK = loadOrigFn<IdNoArgFn>(g_origRpEdSKData);
    id localIdent = nil;
    NSData *localPk = nil;
    NSData *localSk = nil;
    uint32_t selfRewritten = 0;
    uint32_t selfWithSk = 0;
    uint32_t tempSelfObserved = 0;
    NSMutableArray *rewritten = [NSMutableArray arrayWithCapacity:identities.count];

    ScopedInternalCrypto internalGuard;
    for (id ident in identities) {
        if (!ident || ![ident isKindOfClass:rpIdCls] || ![ident respondsToSelector:@selector(type)]) {
            if (ident) {
                [rewritten addObject:ident];
            }
            continue;
        }
        int identType = getRpIdentityType(ident);
        if (identType == kRPIdentityTypeTemporarySelf) {
            if ([ident respondsToSelector:@selector(edPKData)]) {
                id pk = origEdPK ? origEdPK(ident, @selector(edPKData))
                                 : reinterpret_cast<IdNoArgFn>(objc_msgSend)(ident, @selector(edPKData));
                if ([pk isKindOfClass:[NSData class]]) {
                    recordObservedTempSelfPK(static_cast<NSData *>(pk));
                    ++tempSelfObserved;
                }
            }
            [rewritten addObject:ident];
            continue;
        }
        if (identType != kRPIdentityTypeSelf) {
            [rewritten addObject:ident];
            continue;
        }

        id origPk = nil;
        if ([ident respondsToSelector:@selector(edPKData)]) {
            origPk = origEdPK ? origEdPK(ident, @selector(edPKData))
                              : reinterpret_cast<IdNoArgFn>(objc_msgSend)(ident, @selector(edPKData));
            if ([origPk isKindOfClass:[NSData class]] && static_cast<NSData *>(origPk).length == kEd25519KeyLen) {
                recordObservedSelfPK(static_cast<NSData *>(origPk));
            }
        }
        id origSk = nil;
        if ([ident respondsToSelector:@selector(edSKData)]) {
            origSk = origEdSK ? origEdSK(ident, @selector(edSKData))
                              : reinterpret_cast<IdNoArgFn>(objc_msgSend)(ident, @selector(edSKData));
        }

        bool hasValidPk = [origPk isKindOfClass:[NSData class]] && static_cast<NSData *>(origPk).length == kEd25519KeyLen &&
                          [ident respondsToSelector:@selector(setEdPKData:)];
        bool hasValidSk = [origSk isKindOfClass:[NSData class]] && static_cast<NSData *>(origSk).length == kEd25519KeyLen &&
                          [ident respondsToSelector:@selector(setEdSKData:)];
        if (!hasValidPk && !hasValidSk) {
            [rewritten addObject:ident];
            continue;
        }

        if (!localIdent) {
            localIdent = getLocalSigningIdentity();
            if (localIdent) {
                id pkObj = origEdPK ? origEdPK(localIdent, @selector(edPKData))
                                    : reinterpret_cast<IdNoArgFn>(objc_msgSend)(localIdent, @selector(edPKData));
                id skObj = origEdSK ? origEdSK(localIdent, @selector(edSKData))
                                    : reinterpret_cast<IdNoArgFn>(objc_msgSend)(localIdent, @selector(edSKData));
                if ([pkObj isKindOfClass:[NSData class]] && static_cast<NSData *>(pkObj).length == kEd25519KeyLen &&
                    [skObj isKindOfClass:[NSData class]] && static_cast<NSData *>(skObj).length == kEd25519KeyLen) {
                    localPk = static_cast<NSData *>(pkObj);
                    localSk = static_cast<NSData *>(skObj);
                }
            }
        }
        if (!localPk || !localSk) {
            [rewritten addObject:ident];
            continue;
        }

        // Clone via NSSecureCoding so we never mutate a shared RPIdentity instance in-place,
        // and only replace keys that were already populated (never leak localSk into public-only queries).
        id cloned = cloneRpIdentity(ident);
        if (!cloned) {
            os_log_error(compatLog(), "failed to clone RPIdentity Self; leaving original identity untouched");
            [rewritten addObject:ident];
            continue;
        }
        if (hasValidPk) {
            if (origSetEdPK) {
                origSetEdPK(cloned, @selector(setEdPKData:), localPk);
            } else {
                reinterpret_cast<SetIdFn>(objc_msgSend)(cloned, @selector(setEdPKData:), localPk);
            }
        }
        if (hasValidSk) {
            reinterpret_cast<SetIdFn>(objc_msgSend)(cloned, @selector(setEdSKData:), localSk);
            ++selfWithSk;
        }
        [rewritten addObject:cloned];
        ++selfRewritten;
        g_rpClientSelfSubstitutedCount.fetch_add(1, std::memory_order_relaxed);
    }

    if (selfRewritten > 0 || tempSelfObserved > 0) {
        uint32_t logIdx = g_rpClientLogCount.fetch_add(1, std::memory_order_relaxed) + 1;
        if (logIdx <= 4) {
            os_log(compatLog(),
                   "RPClient getIdentities rewrite: hasFlags=%{public}d flags=0x%{public}x total=%{public}lu "
                   "selfSub=%{public}u selfWithSk=%{public}u tempSelfObs=%{public}u",
                   hasFlags ? 1 : 0, flags, static_cast<unsigned long>(identities.count), selfRewritten, selfWithSk,
                   tempSelfObserved);
        }
    }
    return selfRewritten > 0 ? [rewritten copy] : identities;
}

void swizzled_rpClientGetIdentitiesFlags(id self, SEL _cmd, unsigned int flags, id completionObj) {
    RpClientGetIdentitiesFlagsFn orig = loadOrigFn<RpClientGetIdentitiesFlagsFn>(g_origRpClientGetIdentitiesFlags);
    if (!orig) {
        return;
    }
    refreshNearbyIdsStateAsync(false);
    if (t_rpClientGetDepth > 0 || !completionObj || !isAirdropCompatActive() ||
        !shouldScopeRpClientQuery(self, flags, true)) {
        orig(self, _cmd, flags, completionObj);
        return;
    }
    GetIdentitiesCompletionBlock origCompletion = [static_cast<GetIdentitiesCompletionBlock>(completionObj) copy];
    GetIdentitiesCompletionBlock wrappedCompletion = ^(NSArray *identities, NSError *error) {
        NSArray *outIdentities = identities;
        if (!error && identities) {
            outIdentities = rewriteRpClientIdentities(identities, flags, true);
        }
        ScopedSuspendRpClientGetDepth suspendGuard;
        origCompletion(outIdentities, error);
    };
    ScopedRpClientGetDepth depthGuard;
    orig(self, _cmd, flags, wrappedCompletion);
}

void swizzled_rpClientGetIdentities(id self, SEL _cmd, id completionObj) {
    RpClientGetIdentitiesFn orig = loadOrigFn<RpClientGetIdentitiesFn>(g_origRpClientGetIdentities);
    if (!orig) {
        return;
    }
    refreshNearbyIdsStateAsync(false);
    if (t_rpClientGetDepth > 0 || !completionObj || !isAirdropCompatActive() ||
        !shouldScopeRpClientQuery(self, 0u, false)) {
        orig(self, _cmd, completionObj);
        return;
    }
    GetIdentitiesCompletionBlock origCompletion = [static_cast<GetIdentitiesCompletionBlock>(completionObj) copy];
    GetIdentitiesCompletionBlock wrappedCompletion = ^(NSArray *identities, NSError *error) {
        NSArray *outIdentities = identities;
        if (!error && identities) {
            outIdentities = rewriteRpClientIdentities(identities, 0u, false);
        }
        ScopedSuspendRpClientGetDepth suspendGuard;
        origCompletion(outIdentities, error);
    };
    ScopedRpClientGetDepth depthGuard;
    orig(self, _cmd, wrappedCompletion);
}

bool shouldSuppressVerifyIdentity(id rpIdentity) {
    return getRpIdentityType(rpIdentity) == kRPIdentityTypeSameAccountDevice;
}

void noteSameAccountSuppressed(const char *reason) {
    uint32_t count = g_sameAccountSuppressedCount.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count == 1) {
        os_log(compatLog(),
               "suppressed SameAccountDevice RPIdentity %{public}s during RPPairing PairVerify -> -6727",
               reason);
    }
}

BOOL swizzled_rpVerifySignature(id self, SEL _cmd, NSData *signature, NSData *data, NSError *__autoreleasing *error) {
    VerifySigObjFn orig = loadOrigFn<VerifySigObjFn>(g_origRpVerifySignature);
    if (t_internalCryptoDepth == 0 && t_rpPairingVerifyDepth > 0) {
        int identType = getRpIdentityType(self);
        if (identType == kRPIdentityTypeSameAccountDevice) {
            noteSameAccountSuppressed("match");
            if (error) {
                *error = makeNotFoundError();
            }
            return NO;
        }
        BOOL ok = orig ? orig(self, _cmd, signature, data, error) : NO;
        if (ok && (identType == 10 || identType == 13 || identType == 15)) {
            os_log(compatLog(), "passed through paired RPIdentity type=%{public}d during RPPairing PairVerify",
                   identType);
        }
        return ok;
    }
    return orig ? orig(self, _cmd, signature, data, error) : NO;
}

BOOL swizzled_rpVerifySignaturePtr(id self,
                                   SEL _cmd,
                                   const void *sigPtr,
                                   size_t sigLen,
                                   const void *dataPtr,
                                   size_t dataLen,
                                   NSError *__autoreleasing *error) {
    VerifySigPtrFn orig = loadOrigFn<VerifySigPtrFn>(g_origRpVerifySignaturePtr);
    if (t_internalCryptoDepth == 0 && t_rpPairingVerifyDepth > 0) {
        int identType = getRpIdentityType(self);
        if (identType == kRPIdentityTypeSameAccountDevice) {
            noteSameAccountSuppressed("ptr match");
            if (error) {
                *error = makeNotFoundError();
            }
            return NO;
        }
        BOOL ok = orig ? orig(self, _cmd, sigPtr, sigLen, dataPtr, dataLen, error) : NO;
        if (ok && (identType == 10 || identType == 13 || identType == 15)) {
            os_log(compatLog(), "passed through paired RPIdentity ptr type=%{public}d during RPPairing PairVerify",
                   identType);
        }
        return ok;
    }
    return orig ? orig(self, _cmd, sigPtr, sigLen, dataPtr, dataLen, error) : NO;
}

bool rpIdentityHasSecretKey(id rpIdentity) {
    if (!rpIdentity) {
        return false;
    }
    IdNoArgFn origEdSK = loadOrigFn<IdNoArgFn>(g_origRpEdSKData);
    ScopedInternalCrypto internalGuard;
    id sk = origEdSK ? origEdSK(rpIdentity, @selector(edSKData))
                     : reinterpret_cast<IdNoArgFn>(objc_msgSend)(rpIdentity, @selector(edSKData));
    return [sk isKindOfClass:[NSData class]] && static_cast<NSData *>(sk).length == kEd25519KeyLen;
}

NSData *swizzled_rpSignData(id self, SEL _cmd, NSData *data, NSError *__autoreleasing *error) {
    SignDataObjFn orig = loadOrigFn<SignDataObjFn>(g_origRpSignData);
    if (t_internalCryptoDepth == 0 && t_rpPairingServerSignDepth > 0) {
        int identType = getRpIdentityType(self);
        if (identType == kRPIdentityTypeSelf) {
            if (!rpIdentityHasSecretKey(self)) {
                ScopedInternalCrypto internalGuard;
                return orig ? orig(self, _cmd, data, error) : nil;
            }
            NSError *localErr = nil;
            NSData *sig = signWithLocalIdentity(data, &localErr);
            if (sig && sig.length == kEd25519SigLen) {
                t_serverSignOutcome = ServerSignOutcome::LocalSubstituted;
                return sig;
            }
            os_log_error(compatLog(), "local Ed25519 signData failed (code=%{public}ld); falling back to original",
                         static_cast<long>(localErr ? localErr.code : -1));
            if (t_serverSignOutcome == ServerSignOutcome::None) {
                t_serverSignOutcome = ServerSignOutcome::OtherRpIdentity;
            }
            ScopedInternalCrypto internalGuard;
            return orig ? orig(self, _cmd, data, error) : nil;
        }
        NSData *res = nil;
        {
            ScopedInternalCrypto internalGuard;
            res = orig ? orig(self, _cmd, data, error) : nil;
        }
        if ([res isKindOfClass:[NSData class]] && res.length == kEd25519SigLen) {
            if (identType == kRPIdentityTypeTemporarySelf) {
                t_serverSignOutcome = ServerSignOutcome::TempSelfPassthrough;
            } else if (t_serverSignOutcome == ServerSignOutcome::None) {
                t_serverSignOutcome = ServerSignOutcome::OtherRpIdentity;
            }
        }
        return res;
    }
    return orig ? orig(self, _cmd, data, error) : nil;
}

BOOL swizzled_rpSignDataPtr(id self,
                            SEL _cmd,
                            const void *dataPtr,
                            size_t dataLen,
                            uint8_t sigOut[64],
                            NSError *__autoreleasing *error) {
    SignDataPtrFn orig = loadOrigFn<SignDataPtrFn>(g_origRpSignDataPtr);
    if (t_internalCryptoDepth == 0 && t_rpPairingServerSignDepth > 0) {
        int identType = getRpIdentityType(self);
        if (identType == kRPIdentityTypeSelf) {
            if (!rpIdentityHasSecretKey(self)) {
                ScopedInternalCrypto internalGuard;
                return orig ? orig(self, _cmd, dataPtr, dataLen, sigOut, error) : NO;
            }
            NSError *localErr = nil;
            if (signPtrWithLocalIdentity(dataPtr, dataLen, sigOut, &localErr)) {
                t_serverSignOutcome = ServerSignOutcome::LocalSubstituted;
                return YES;
            }
            os_log_error(compatLog(), "local Ed25519 signDataPtr failed (code=%{public}ld); falling back to original",
                         static_cast<long>(localErr ? localErr.code : -1));
            if (t_serverSignOutcome == ServerSignOutcome::None) {
                t_serverSignOutcome = ServerSignOutcome::OtherRpIdentity;
            }
            ScopedInternalCrypto internalGuard;
            return orig ? orig(self, _cmd, dataPtr, dataLen, sigOut, error) : NO;
        }
        BOOL ok = NO;
        {
            ScopedInternalCrypto internalGuard;
            ok = orig ? orig(self, _cmd, dataPtr, dataLen, sigOut, error) : NO;
        }
        if (ok) {
            if (identType == kRPIdentityTypeTemporarySelf) {
                t_serverSignOutcome = ServerSignOutcome::TempSelfPassthrough;
            } else if (t_serverSignOutcome == ServerSignOutcome::None) {
                t_serverSignOutcome = ServerSignOutcome::OtherRpIdentity;
            }
        }
        return ok;
    }
    return orig ? orig(self, _cmd, dataPtr, dataLen, sigOut, error) : NO;
}

id swizzled_rpEdPKData(id self, SEL _cmd) {
    IdNoArgFn orig = loadOrigFn<IdNoArgFn>(g_origRpEdPKData);
    if (t_internalCryptoDepth == 0 && t_rpPairingVerifyDepth > 0 && shouldSuppressVerifyIdentity(self)) {
        noteSameAccountSuppressed("edPKData");
        return nil;
    }
    id pk = orig ? orig(self, _cmd) : nil;
    int identType = (t_internalCryptoDepth == 0) ? getRpIdentityType(self) : 0;
    if (t_internalCryptoDepth == 0 && pk) {
        if (identType == kRPIdentityTypeTemporarySelf) {
            recordObservedTempSelfPK(static_cast<NSData *>(pk));
        } else if (identType == kRPIdentityTypeSelf) {
            recordObservedSelfPK(static_cast<NSData *>(pk));
        }
    }
    if (t_internalCryptoDepth == 0 && t_rpPairingServerSignDepth > 0 && identType == kRPIdentityTypeSelf &&
        [pk isKindOfClass:[NSData class]] && static_cast<NSData *>(pk).length == kEd25519KeyLen &&
        rpIdentityHasSecretKey(self)) {
        // Keep edPKData consistent with substituted edSKData without breaking public-only/keyless Self.
        id localIdent = getLocalSigningIdentity();
        if (localIdent && orig) {
            ScopedInternalCrypto internalGuard;
            id localPk = orig(localIdent, @selector(edPKData));
            if ([localPk isKindOfClass:[NSData class]] && static_cast<NSData *>(localPk).length == kEd25519KeyLen) {
                return localPk;
            }
        }
    }
    return pk;
}

void swizzled_rpSetEdPKData(id self, SEL _cmd, id pk) {
    SetIdFn orig = loadOrigFn<SetIdFn>(g_origRpSetEdPKData);
    if (orig) {
        orig(self, _cmd, pk);
    }
    if (t_internalCryptoDepth == 0 && pk) {
        int identType = getRpIdentityType(self);
        if (identType == kRPIdentityTypeTemporarySelf) {
            recordObservedTempSelfPK(static_cast<NSData *>(pk));
        } else if (identType == kRPIdentityTypeSelf) {
            recordObservedSelfPK(static_cast<NSData *>(pk));
        }
    }
}

id swizzled_rpEdSKData(id self, SEL _cmd) {
    IdNoArgFn orig = loadOrigFn<IdNoArgFn>(g_origRpEdSKData);
    id origSk = orig ? orig(self, _cmd) : nil;
    if (t_internalCryptoDepth == 0 && t_rpPairingServerSignDepth > 0) {
        int identType = getRpIdentityType(self);
        if (identType == kRPIdentityTypeSelf) {
            if (![origSk isKindOfClass:[NSData class]] || static_cast<NSData *>(origSk).length != kEd25519KeyLen) {
                return origSk;
            }
            id localIdent = getLocalSigningIdentity();
            if (localIdent && orig) {
                ScopedInternalCrypto internalGuard;
                id localSk = orig(localIdent, @selector(edSKData));
                if ([localSk isKindOfClass:[NSData class]] && static_cast<NSData *>(localSk).length == kEd25519KeyLen) {
                    t_serverSignLocalSkReturned = true;
                    return localSk;
                }
            }
        }
    }
    return origSk;
}

bool isScopedRPPairingSession(id session, uint32_t *outSessionType) {
    if (!session) {
        return false;
    }
    id labelObj = reinterpret_cast<IdNoArgFn>(objc_msgSend)(session, @selector(label));
    if (![labelObj isKindOfClass:[NSString class]]) {
        return false;
    }
    NSString *label = static_cast<NSString *>(labelObj);
    if (![label hasPrefix:@"RPPairing"]) {
        return false;
    }
    uint32_t sessionType = reinterpret_cast<UInt32NoArgFn>(objc_msgSend)(session, @selector(sessionType));
    if (sessionType != kCUPairingSessionTypePairVerifyClient &&
        sessionType != kCUPairingSessionTypePairVerifyServer) {
        return false;
    }
    if (outSessionType) {
        *outSessionType = sessionType;
    }
    return true;
}

void swizzled_cuActivate(id self, SEL _cmd) {
    refreshNearbyIdsStateAsync(false);
    uint32_t sessionType = 0;
    if (isAirdropCompatActive() && isScopedRPPairingSession(self, &sessionType) &&
        !objc_getAssociatedObject(self, &kWrappedSessionAssocKey)) {
        objc_setAssociatedObject(self, &kWrappedSessionAssocKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        g_scopedSessionsCount.fetch_add(1, std::memory_order_relaxed);

        // 1. Wrap verifySignatureHandler for BOTH RPPairingClient (3) and RPPairingDistributedActor-* (4).
        id verifyObj = reinterpret_cast<IdNoArgFn>(objc_msgSend)(self, @selector(verifySignatureHandler));
        if (verifyObj) {
            VerifySignatureBlock origVerify = [static_cast<VerifySignatureBlock>(verifyObj) copy];
            VerifySignatureBlock wrappedVerify = ^BOOL(uint32_t flags, NSData *data, NSData *signature,
                                                       NSError *__autoreleasing *outError) {
                if (!isAirdropCompatActive()) {
                    return origVerify(flags, data, signature, outError);
                }
                ScopedVerifyDepth guard;
                return origVerify(flags, data, signature, outError);
            };
            reinterpret_cast<SetIdFn>(objc_msgSend)(self, @selector(setVerifySignatureHandler:), wrappedVerify);
        }

        // 2. Wrap signDataHandler for BOTH RPPairing* PairVerifyServer (4, M2) and PairVerifyClient
        //    (3, M3) so iCloud-synced Self (type 1) signatures consistently use our persistent
        //    local-only Ed25519 key (matching the public key returned by RPClient getIdentities
        //    during 6-digit AirDrop Code pairing) while TemporarySelf (type 14) passes through
        //    untouched. CLinkCnx-* / AirPlay / PairSetup are never scoped here.
        if (sessionType == kCUPairingSessionTypePairVerifyServer ||
            sessionType == kCUPairingSessionTypePairVerifyClient) {
            id signObj = reinterpret_cast<IdNoArgFn>(objc_msgSend)(self, @selector(signDataHandler));
            if (signObj) {
                SignDataBlock origSign = [static_cast<SignDataBlock>(signObj) copy];
                SignDataBlock wrappedSign = ^NSData *(uint32_t flags, NSData *data, NSError *__autoreleasing *outError) {
                    if (!isAirdropCompatActive() || !data || ![data isKindOfClass:[NSData class]]) {
                        return origSign(flags, data, outError);
                    }
                    ServerSignOutcome outcome = ServerSignOutcome::None;
                    bool localSkReturned = false;
                    NSData *origResult = nil;
                    {
                        ScopedServerSignScope scope;
                        origResult = origSign(flags, data, outError);
                        outcome = t_serverSignOutcome;
                        localSkReturned = t_serverSignLocalSkReturned;
                    }
                    if (outcome == ServerSignOutcome::LocalSubstituted) {
                        if (origResult && [origResult isKindOfClass:[NSData class]] &&
                            origResult.length == kEd25519SigLen) {
                            noteServerLocalSign();
                        }
                        return origResult;
                    }
                    if (outcome == ServerSignOutcome::TempSelfPassthrough) {
                        if (origResult && [origResult isKindOfClass:[NSData class]] &&
                            origResult.length == kEd25519SigLen) {
                            uint32_t n = g_serverTempSelfPassthroughCount.fetch_add(1, std::memory_order_relaxed) + 1;
                            if (n == 1) {
                                os_log(compatLog(),
                                       "preserved TemporarySelf (type 14) signature during RPPairing PairVerify");
                            }
                        }
                        return origResult;
                    }
                    if (outcome == ServerSignOutcome::OtherRpIdentity) {
                        return origResult;
                    }
                    // Never synthesize a signature if origSign failed or returned invalid data.
                    if (!origResult || ![origResult isKindOfClass:[NSData class]] ||
                        origResult.length != kEd25519SigLen) {
                        return origResult;
                    }
                    // origSign produced a valid 64-byte signature without invoking RPIdentity signData*
                    // (e.g. Mode 2 via edSKData + CUPairingIdentity, or Mode 3 via cached raw key bytes).
                    // Classify cryptographically so probing candidate edSKData properties never poisons Mode 3.
                    if (localSkReturned && signatureMatchesLocalIdentity(origResult, data)) {
                        noteServerLocalSign();
                        return origResult;
                    }
                    if (signatureMatchesObservedTempSelf(origResult, data)) {
                        uint32_t n = g_serverTempSelfPassthroughCount.fetch_add(1, std::memory_order_relaxed) + 1;
                        if (n == 1) {
                            os_log(compatLog(),
                                   "preserved TemporarySelf (type 14) signature during RPPairing PairVerify");
                        }
                        return origResult;
                    }
                    if (!signatureMatchesObservedSelf(origResult, data)) {
                        return origResult;
                    }
                    NSError *localErr = nil;
                    NSData *sig = signWithLocalIdentity(data, &localErr);
                    if (sig && sig.length == kEd25519SigLen) {
                        noteServerLocalSign();
                        return sig;
                    }
                    os_log_error(compatLog(),
                                 "local-only Ed25519 fallback sign failed (code=%{public}ld); keeping original",
                                 static_cast<long>(localErr ? localErr.code : -1));
                    return origResult;
                };
                reinterpret_cast<SetIdFn>(objc_msgSend)(self, @selector(setSignDataHandler:), wrappedSign);
            }
        }
    }
    VoidNoArgFn origActivate = loadOrigFn<VoidNoArgFn>(g_origCuActivate);
    if (origActivate) {
        origActivate(self, _cmd);
    }
}

struct MethodPatchSpec {
    Class cls;
    SEL sel;
    IMP replacement;
    std::atomic<IMP> *outOriginal;
    bool required;
};

template <typename Fn>
MethodPatchSpec makePatchSpec(Class cls, SEL sel, Fn replacement, std::atomic<IMP> *outOriginal, bool required) {
    return MethodPatchSpec{
        cls,
        sel,
        reinterpret_cast<IMP>(replacement),
        outOriginal,
        required,
    };
}

bool installMethodPatchTable(const MethodPatchSpec *specs, size_t count) {
    if (!specs || count == 0 || count > 16) {
        return false;
    }
    // Phase 1: pre-validate every required class and method BEFORE modifying any IMP.
    for (size_t i = 0; i < count; ++i) {
        if (!specs[i].required) {
            continue;
        }
        if (!specs[i].cls || !specs[i].sel || !specs[i].replacement ||
            class_getInstanceMethod(specs[i].cls, specs[i].sel) == nullptr) {
            return false;
        }
    }
    // Phase 2: pre-publish each original IMP before method_setImplementation so concurrent
    // callers entering the wrapper can never observe a nil original IMP; roll back on error.
    Method appliedMethods[16] = {};
    IMP appliedOriginals[16] = {};
    size_t appliedCount = 0;

    for (size_t i = 0; i < count; ++i) {
        if (!specs[i].cls || !specs[i].sel || !specs[i].replacement) {
            continue;
        }
        Method m = class_getInstanceMethod(specs[i].cls, specs[i].sel);
        if (!m) {
            continue;
        }
        IMP cur = method_getImplementation(m);
        if (!cur) {
            if (specs[i].required) {
                for (size_t j = appliedCount; j > 0; --j) {
                    size_t idx = j - 1;
                    (void)method_setImplementation(appliedMethods[idx], appliedOriginals[idx]);
                }
                return false;
            }
            continue;
        }
        if (specs[i].outOriginal) {
            specs[i].outOriginal->store(cur, std::memory_order_release);
        }
        IMP prev = method_setImplementation(m, specs[i].replacement);
        if (!prev) {
            if (specs[i].required) {
                for (size_t j = appliedCount; j > 0; --j) {
                    size_t idx = j - 1;
                    (void)method_setImplementation(appliedMethods[idx], appliedOriginals[idx]);
                }
                return false;
            }
            continue;
        }
        if (specs[i].outOriginal && prev != cur) {
            specs[i].outOriginal->store(prev, std::memory_order_release);
        }
        appliedMethods[appliedCount] = m;
        appliedOriginals[appliedCount] = prev;
        ++appliedCount;
    }
    return true;
}

template <typename Fn>
bool swizzleMethod(Class cls, SEL sel, Fn replacement, std::atomic<IMP> *outOriginal) {
    Method m = class_getInstanceMethod(cls, sel);
    if (!m) {
        return false;
    }
    IMP cur = method_getImplementation(m);
    if (!cur) {
        return false;
    }
    if (outOriginal) {
        outOriginal->store(cur, std::memory_order_release);
    }
    IMP prev = method_setImplementation(m, reinterpret_cast<IMP>(replacement));
    if (outOriginal && prev && prev != cur) {
        outOriginal->store(prev, std::memory_order_release);
    }
    return prev != nullptr;
}

void installIdsObserverHooks(void) {
    Class idsCls = objc_getClass("IDSService");
    if (!idsCls) {
        (void)dlopen("/System/Library/PrivateFrameworks/IDS.framework/IDS", RTLD_LAZY | RTLD_LOCAL);
        idsCls = objc_getClass("IDSService");
    }
    if (!idsCls) {
        return;
    }
    (void)swizzleMethod(idsCls, @selector(initWithService:), swizzled_idsInit1, &g_origIdsInit1);
    (void)swizzleMethod(idsCls, @selector(initWithService:commands:), swizzled_idsInit2Id, &g_origIdsInit2Id);
    (void)swizzleMethod(idsCls, @selector(initWithService:manuallyAckMessages:), swizzled_idsInit2Bool,
                        &g_origIdsInit2Bool);
    (void)swizzleMethod(idsCls, @selector(initWithService:commands:manuallyAckMessages:), swizzled_idsInit3,
                        &g_origIdsInit3);
    (void)swizzleMethod(idsCls, @selector(initWithService:serviceDomain:), swizzled_idsInit2Domain,
                        &g_origIdsInit2Domain);
}

bool installAirdropCompatHooks(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Class cuSessCls = objc_getClass("CUPairingSession");
        if (!cuSessCls) {
            (void)dlopen("/System/Library/PrivateFrameworks/CoreUtils.framework/CoreUtils", RTLD_LAZY | RTLD_LOCAL);
            cuSessCls = objc_getClass("CUPairingSession");
        }
        Class rpIdCls = objc_getClass("RPIdentity");
        Class rpClientCls = objc_getClass("RPClient");
        if (!rpIdCls || !rpClientCls) {
            (void)dlopen("/System/Library/PrivateFrameworks/Rapport.framework/Rapport", RTLD_LAZY | RTLD_LOCAL);
            rpIdCls = objc_getClass("RPIdentity");
            rpClientCls = objc_getClass("RPClient");
        }
        if (!cuSessCls || !rpIdCls || !rpClientCls) {
            os_log_error(compatLog(), "CoreUtils/Rapport pairing classes unavailable");
            return;
        }

        // Zero XPC inside +load: IDS/SEP state initializes lazily post-main in isAirdropCompatActive()
        // and updates asynchronously via IDSService observation / swizzled_cuActivate.
        const MethodPatchSpec specs[] = {
            makePatchSpec(cuSessCls, @selector(activate), swizzled_cuActivate, &g_origCuActivate, true),
            makePatchSpec(rpIdCls, @selector(verifySignature:data:error:), swizzled_rpVerifySignature,
                          &g_origRpVerifySignature, true),
            makePatchSpec(rpIdCls, @selector(verifySignaturePtr:signatureLen:dataPtr:dataLen:error:),
                          swizzled_rpVerifySignaturePtr, &g_origRpVerifySignaturePtr, true),
            makePatchSpec(rpIdCls, @selector(signData:error:), swizzled_rpSignData, &g_origRpSignData, true),
            makePatchSpec(rpIdCls, @selector(signDataPtr:dataLen:signatureBytes:error:), swizzled_rpSignDataPtr,
                          &g_origRpSignDataPtr, true),
            makePatchSpec(rpIdCls, @selector(edPKData), swizzled_rpEdPKData, &g_origRpEdPKData, true),
            makePatchSpec(rpIdCls, @selector(setEdPKData:), swizzled_rpSetEdPKData, &g_origRpSetEdPKData, false),
            makePatchSpec(rpIdCls, @selector(edSKData), swizzled_rpEdSKData, &g_origRpEdSKData, true),
            makePatchSpec(rpClientCls, @selector(getIdentitiesWithFlags:completion:),
                          swizzled_rpClientGetIdentitiesFlags, &g_origRpClientGetIdentitiesFlags, true),
            makePatchSpec(rpClientCls, @selector(getIdentitiesWithCompletion:), swizzled_rpClientGetIdentities,
                          &g_origRpClientGetIdentities, false),
        };
        if (installMethodPatchTable(specs, sizeof(specs) / sizeof(specs[0]))) {
            installIdsObserverHooks();
            g_hooksInstalled.store(true, std::memory_order_release);
            os_log(compatLog(), "installed rapportd same-Apple-ID AirDrop compatibility hooks");
        } else {
            os_log_error(compatLog(), "failed to install required rapportd AirDrop compatibility hooks; rolled back");
        }
    });
    return g_hooksInstalled.load(std::memory_order_acquire);
}

bool isRapportdProcess(void) {
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
    const char *force = getenv("UNIXNU_AIRDROP_COMPAT_FORCE");
    if (force && strcmp(force, "1") == 0) {
        return true;
    }
#endif
    CFBundleRef mainBundle = CFBundleGetMainBundle();
    CFStringRef bundleID = mainBundle ? CFBundleGetIdentifier(mainBundle) : nullptr;
    if (bundleID && CFEqual(bundleID, CFSTR("com.apple.rapportd"))) {
        return true;
    }
    char pathBuf[1024];
    uint32_t size = sizeof(pathBuf);
    if (_NSGetExecutablePath(pathBuf, &size) == 0) {
        static const char kSuffix[] = "/rapportd";
        size_t len = strlen(pathBuf);
        size_t slen = sizeof(kSuffix) - 1;
        if (len >= slen && strcmp(pathBuf + len - slen, kSuffix) == 0) {
            return true;
        }
    }
    return false;
}

void unixnu_airdrop_compat_entry(void) {
    bool keepEnv = false;
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
    const char *keepEnvVal = getenv("UNIXNU_AIRDROP_COMPAT_KEEP_ENV");
    keepEnv = (keepEnvVal && strcmp(keepEnvVal, "1") == 0);
#endif
    if (!keepEnv) {
        unsetenv("DYLD_INSERT_LIBRARIES");
    }
    const char *disabled = getenv("UNIXNU_AIRDROP_COMPAT_DISABLE");
    if (disabled && strcmp(disabled, "1") == 0) {
        g_disabledByEnv.store(true, std::memory_order_relaxed);
        return;
    }
#ifdef UNIXNU_AIRDROP_COMPAT_TESTING
    const char *forceActive = getenv("UNIXNU_AIRDROP_COMPAT_FORCE_ACTIVE");
    if (forceActive && strcmp(forceActive, "1") == 0) {
        g_forceActive.store(true, std::memory_order_relaxed);
        g_nearbyIdsOverride.store(true, std::memory_order_relaxed);
        g_nearbyIdsState.store(0, std::memory_order_release);
    }
#endif
    if (!isRapportdProcess()) {
        return;
    }
    // Keep +load strictly free of synchronous or eager XPC calls.
    (void)installAirdropCompatHooks();
}

}  // namespace

#ifdef UNIXNU_AIRDROP_COMPAT_TESTING

extern "C" __attribute__((visibility("default"))) int unixnu_airdrop_compat_install_for_testing(int force_active) {
    const char *disabled = getenv("UNIXNU_AIRDROP_COMPAT_DISABLE");
    g_disabledByEnv.store(disabled && strcmp(disabled, "1") == 0, std::memory_order_relaxed);
    if (force_active) {
        g_forceActive.store(true, std::memory_order_relaxed);
        g_nearbyIdsOverride.store(true, std::memory_order_relaxed);
        g_nearbyIdsState.store(0, std::memory_order_release);
    }
    return installAirdropCompatHooks() ? 1 : 0;
}

extern "C" __attribute__((visibility("default"))) void unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(
    int registered) {
    g_nearbyIdsOverride.store(true, std::memory_order_relaxed);
    dispatch_sync(idsProbeQueue(), ^{
    });
    g_nearbyIdsState.store(registered != 0 ? 1 : 0, std::memory_order_release);
}

extern "C" __attribute__((visibility("default"))) int unixnu_airdrop_compat_evaluate_ids_service_for_testing(
    id service) {
    return evaluateIdsService(service) == IdsRegistrationState::Registered ? 1 : 0;
}

extern "C" __attribute__((visibility("default"))) int
unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(id service) {
    return static_cast<int>(evaluateIdsService(service));
}

extern "C" __attribute__((visibility("default"))) void
unixnu_airdrop_compat_set_ids_fallback_factory_for_testing(IdsFallbackFactoryFn factory) {
    g_testIdsFallbackFactory.store(factory, std::memory_order_release);
}

extern "C" __attribute__((visibility("default"))) void unixnu_airdrop_compat_clear_ids_override_for_testing(void) {
    g_forceActive.store(false, std::memory_order_relaxed);
    g_nearbyIdsOverride.store(false, std::memory_order_relaxed);
    g_lastIdsRefreshNs.store(0, std::memory_order_relaxed);
}

extern "C" __attribute__((visibility("default"))) void unixnu_airdrop_compat_observe_ids_service_for_testing(
    id service,
    NSString *serviceName) {
    observeIdsService(service, serviceName);
}

extern "C" __attribute__((visibility("default"))) void unixnu_airdrop_compat_refresh_ids_sync_for_testing(void) {
    refreshNearbyIdsStateAsync(true);
    dispatch_sync(idsProbeQueue(), ^{});
}

extern "C" __attribute__((visibility("default"))) int unixnu_airdrop_compat_test_atomic_patch_rollback_for_testing(
    Class targetClass,
    SEL existingSel,
    SEL missingSel,
    IMP replacement) {
    std::atomic<IMP> origExisting{nullptr};
    std::atomic<IMP> origMissing{nullptr};
    const MethodPatchSpec specs[] = {
        MethodPatchSpec{targetClass, existingSel, replacement, &origExisting, true},
        MethodPatchSpec{targetClass, missingSel, replacement, &origMissing, true},
    };
    return installMethodPatchTable(specs, sizeof(specs) / sizeof(specs[0])) ? 1 : 0;
}

extern "C" __attribute__((visibility("default"))) NSData *unixnu_airdrop_compat_copy_local_public_key_for_testing(
    void) {
    id ident = getLocalSigningIdentity();
    if (!ident) {
        return nil;
    }
    ScopedInternalCrypto internalGuard;
    IdNoArgFn origEdPK = loadOrigFn<IdNoArgFn>(g_origRpEdPKData);
    NSData *pk = origEdPK ? origEdPK(ident, @selector(edPKData))
                          : reinterpret_cast<IdNoArgFn>(objc_msgSend)(ident, @selector(edPKData));
    return [pk copy];
}

extern "C" __attribute__((visibility("default"))) void unixnu_airdrop_compat_reset_local_identity_for_testing(void) {
    RuntimeObjects &objs = runtimeObjects();
    id oldLocal = nil;
    {
        ScopedPthreadMutex initGuard(g_keyInitMutex);
        ScopedUnfairLock lock(g_keyLock);
        oldLocal = objs.localIdentity;
        objs.localIdentity = nil;
        g_hasLocalPKCache = false;
        secureZero(g_localPKCache, sizeof(g_localPKCache));
    }
    (void)oldLocal;
    oldLocal = nil;
}

extern "C" __attribute__((visibility("default"))) uint32_t unixnu_airdrop_compat_suppressed_count_for_testing(void) {
    return g_sameAccountSuppressedCount.load(std::memory_order_relaxed);
}

extern "C" __attribute__((visibility("default"))) uint32_t unixnu_airdrop_compat_server_sign_count_for_testing(void) {
    return g_serverLocalSignCount.load(std::memory_order_relaxed);
}

extern "C" __attribute__((visibility("default"))) uint32_t unixnu_airdrop_compat_temp_self_passthrough_count_for_testing(
    void) {
    return g_serverTempSelfPassthroughCount.load(std::memory_order_relaxed);
}

extern "C" __attribute__((visibility("default"))) uint32_t unixnu_airdrop_compat_scoped_sessions_count_for_testing(
    void) {
    return g_scopedSessionsCount.load(std::memory_order_relaxed);
}

extern "C" __attribute__((visibility("default"))) uint32_t
unixnu_airdrop_compat_rpclient_self_substituted_count_for_testing(void) {
    return g_rpClientSelfSubstitutedCount.load(std::memory_order_relaxed);
}

extern "C" __attribute__((visibility("default"))) NSArray *
unixnu_airdrop_compat_rewrite_rpclient_identities_for_testing(NSArray *identities, unsigned int flags) {
    return rewriteRpClientIdentities(identities, flags, true);
}

extern "C" __attribute__((visibility("default"))) int unixnu_airdrop_compat_is_active_for_testing(void) {
    return isAirdropCompatActive() ? 1 : 0;
}

extern "C" __attribute__((visibility("default"))) int unixnu_airdrop_compat_hooks_installed_for_testing(void) {
    return g_hooksInstalled.load(std::memory_order_acquire) ? 1 : 0;
}

#endif  // UNIXNU_AIRDROP_COMPAT_TESTING

@interface UniXNUAirdropCompatBootstrap : NSObject
@end

@implementation UniXNUAirdropCompatBootstrap
+ (void)load {
    unixnu_airdrop_compat_entry();
}
@end
