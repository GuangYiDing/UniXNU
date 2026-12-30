#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Host ASan/UBSan and arm64e packaging tests for libunixnu_airdrop_compat.dylib."""
from __future__ import annotations

import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
AIRDROP_COMPAT_DIR = ROOT / "scripts/airdrop-compat"
BUILD_BOOT_RUNTIME = ROOT / "scripts/build-boot-runtime.py"
PATCH = ROOT / "profiles/os/macos-27.3-26C5035r/patches/xnu-12377/owner-compat-inject.patch"

HARNESS_MM = r"""
#import <CoreFoundation/CoreFoundation.h>
#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>
#import <objc/message.h>
#import <objc/runtime.h>

#include <assert.h>
#include <dirent.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

using IdsFallbackFactoryFn = id (*)(void);

extern "C" int unixnu_airdrop_compat_install_for_testing(int force_active);
extern "C" void unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(int registered);
extern "C" int unixnu_airdrop_compat_evaluate_ids_service_for_testing(id service);
extern "C" int unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(id service);
extern "C" void unixnu_airdrop_compat_set_ids_fallback_factory_for_testing(IdsFallbackFactoryFn factory);
extern "C" void unixnu_airdrop_compat_clear_ids_override_for_testing(void);
extern "C" void unixnu_airdrop_compat_observe_ids_service_for_testing(id service, NSString *serviceName);
extern "C" void unixnu_airdrop_compat_refresh_ids_sync_for_testing(void);
extern "C" int unixnu_airdrop_compat_test_atomic_patch_rollback_for_testing(
    Class targetClass, SEL existingSel, SEL missingSel, IMP replacement);
extern "C" NSData *unixnu_airdrop_compat_copy_local_public_key_for_testing(void);
extern "C" void unixnu_airdrop_compat_reset_local_identity_for_testing(void);
extern "C" uint32_t unixnu_airdrop_compat_suppressed_count_for_testing(void);
extern "C" uint32_t unixnu_airdrop_compat_server_sign_count_for_testing(void);
extern "C" uint32_t unixnu_airdrop_compat_temp_self_passthrough_count_for_testing(void);
extern "C" uint32_t unixnu_airdrop_compat_scoped_sessions_count_for_testing(void);
extern "C" uint32_t unixnu_airdrop_compat_rpclient_self_substituted_count_for_testing(void);
extern "C" NSArray *unixnu_airdrop_compat_rewrite_rpclient_identities_for_testing(NSArray *identities, unsigned int flags);
extern "C" int unixnu_airdrop_compat_is_active_for_testing(void);
extern "C" int unixnu_airdrop_compat_hooks_installed_for_testing(void);

@interface MockIDSAccount : NSObject
@property (nonatomic, assign) BOOL isActive;
@property (nonatomic, assign) BOOL canSend;
@property (nonatomic, assign) int registrationStatus;
@end
@implementation MockIDSAccount
@end

@interface MockIDSService : NSObject
@property (nonatomic, assign) BOOL canSend;
@property (nonatomic, copy) NSArray *devices;
@property (nonatomic, copy) NSSet *accounts;
@end
@implementation MockIDSService
@end

@interface MockPartialInstallTarget : NSObject
- (int)existingProbe;
@end
@implementation MockPartialInstallTarget
- (int)existingProbe {
    return 42;
}
@end

@interface DummyKVOObserver : NSObject
@end
@implementation DummyKVOObserver
- (void)observeValueForKeyPath:(NSString *)keyPath
                      ofObject:(id)object
                        change:(NSDictionary *)change
                       context:(void *)context {
    (void)keyPath;
    (void)object;
    (void)change;
    (void)context;
}
@end

static int fakePartialInstallImp(id _self, SEL _cmd) {
    (void)_self;
    (void)_cmd;
    return 999;
}

static __strong NSArray *g_cannedRpClientIdentities = nil;
static int g_fallbackFactoryCalls = 0;
static __strong MockIDSService *g_fallbackSvc1 = nil;
static __strong MockIDSService *g_fallbackSvc2 = nil;
static __strong id g_fallbackUnavailableObj = nil;

static id testIdsFallbackFactory(void) {
    int call = ++g_fallbackFactoryCalls;
    if (call == 1) {
        return nil;  // Simulate initial creation failure.
    }
    if (call == 2) {
        return g_fallbackSvc1;
    }
    if (call == 3) {
        return g_fallbackSvc2;
    }
    return g_fallbackUnavailableObj;
}

static id makeRpIdentity(int type) {
    Class cuIdCls = objc_getClass("CUPairingIdentity");
    Class rpIdCls = objc_getClass("RPIdentity");
    assert(cuIdCls != Nil && rpIdCls != Nil);
    id cid = [[cuIdCls alloc] init];
    ((void (*)(id, SEL))objc_msgSend)(cid, sel_registerName("setRandomKeyPair"));
    NSData *pk = ((NSData *(*)(id, SEL))objc_msgSend)(cid, sel_registerName("publicKey"));
    NSData *sk = ((NSData *(*)(id, SEL))objc_msgSend)(cid, sel_registerName("secretKey"));
    assert(pk.length == 32 && sk.length == 32);
    id rpid = ((id (*)(id, SEL, int))objc_msgSend)([rpIdCls alloc], sel_registerName("initWithType:"), type);
    ((void (*)(id, SEL, id))objc_msgSend)(rpid, sel_registerName("setEdPKData:"), pk);
    ((void (*)(id, SEL, id))objc_msgSend)(rpid, sel_registerName("setEdSKData:"), sk);
    return rpid;
}

static id makeRpVerifyOnly(int type, NSData *pk) {
    Class rpIdCls = objc_getClass("RPIdentity");
    id rpid = ((id (*)(id, SEL, int))objc_msgSend)([rpIdCls alloc], sel_registerName("initWithType:"), type);
    ((void (*)(id, SEL, id))objc_msgSend)(rpid, sel_registerName("setEdPKData:"), pk);
    ((void (*)(id, SEL, id))objc_msgSend)(rpid, sel_registerName("setEdSKData:"), nil);
    return rpid;
}

struct HandshakeResult {
    long clientErrCode = -99999;
    long serverErrCode = -99999;
    bool clientSawNilEdPKOnSameAcct = false;
    bool clientSawValidEdPKOnPaired = false;
};

static HandshakeResult runPairVerify(NSString *clientLabel,
                                     NSString *serverLabel,
                                     NSArray *clientVerifyCandidates,
                                     id clientSignId,
                                     id serverSignId,
                                     NSArray *serverVerifyCandidates,
                                     bool usePtrVerify,
                                     int serverSignMode /* 0=signData, 1=signDataPtr, 2=edSKData+sign, 3=rawCached */) {
    Class cuSessCls = objc_getClass("CUPairingSession");
    assert(cuSessCls != Nil);

    dispatch_queue_t q = dispatch_queue_create("org.unixnu.test.pv", DISPATCH_QUEUE_SERIAL);
    id client = [[cuSessCls alloc] init];
    id server = [[cuSessCls alloc] init];

    ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setDispatchQueue:"), q);
    ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setDispatchQueue:"), q);
    ((void (*)(id, SEL, unsigned int))objc_msgSend)(client, sel_registerName("setSessionType:"), 3u);
    ((void (*)(id, SEL, unsigned int))objc_msgSend)(server, sel_registerName("setSessionType:"), 4u);
    ((void (*)(id, SEL, unsigned int))objc_msgSend)(client, sel_registerName("setFlags:"), 4u);
    ((void (*)(id, SEL, unsigned int))objc_msgSend)(server, sel_registerName("setFlags:"), 4u);
    ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setLabel:"), clientLabel);
    ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setLabel:"), serverLabel);

    ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setSendDataHandler:"),
        ^(unsigned int flags, NSData *data) {
            (void)flags;
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("receivedData:"), data);
        });
    ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setSendDataHandler:"),
        ^(unsigned int flags, NSData *data) {
            (void)flags;
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("receivedData:"), data);
        });

    // For mode 3 (rawCached), pre-extract key bytes before signDataHandler runs (simulating cached raw key bytes).
    NSData *cachedPK = nil;
    NSData *cachedSK = nil;
    if (serverSignMode == 3 && serverSignId) {
        cachedPK = ((NSData *(*)(id, SEL))objc_msgSend)(serverSignId, sel_registerName("edPKData"));
        cachedSK = ((NSData *(*)(id, SEL))objc_msgSend)(serverSignId, sel_registerName("edSKData"));
    }

    ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setSignDataHandler:"),
        ^NSData *(uint32_t flags, NSData *data, NSError **outErr) {
            (void)flags;
            if (serverSignMode == 0) {
                return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                    serverSignId, sel_registerName("signData:error:"), data, outErr);
            } else if (serverSignMode == 1) {
                uint8_t sigBuf[64];
                BOOL ok = ((BOOL (*)(id, SEL, const void *, size_t, uint8_t[64], NSError **))objc_msgSend)(
                    serverSignId, sel_registerName("signDataPtr:dataLen:signatureBytes:error:"),
                    data.bytes, data.length, sigBuf, outErr);
                return ok ? [NSData dataWithBytes:sigBuf length:64] : nil;
            } else if (serverSignMode == 2) {
                NSData *pk = ((NSData *(*)(id, SEL))objc_msgSend)(serverSignId, sel_registerName("edPKData"));
                NSData *sk = ((NSData *(*)(id, SEL))objc_msgSend)(serverSignId, sel_registerName("edSKData"));
                assert(pk != nil && pk.length == 32 && sk != nil && sk.length == 32);
                Class cuIdCls = objc_getClass("CUPairingIdentity");
                id tmp = [[cuIdCls alloc] init];
                ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"), pk);
                ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"), sk);
                return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                    tmp, sel_registerName("signData:error:"), data, outErr);
            } else {
                Class cuIdCls = objc_getClass("CUPairingIdentity");
                id tmp = [[cuIdCls alloc] init];
                ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"), cachedPK);
                ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"), cachedSK);
                return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                    tmp, sel_registerName("signData:error:"), data, outErr);
            }
        });

    ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setSignDataHandler:"),
        ^NSData *(uint32_t flags, NSData *data, NSError **outErr) {
            (void)flags;
            return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                clientSignId, sel_registerName("signData:error:"), data, outErr);
        });

    __block HandshakeResult res;

    ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setVerifySignatureHandler:"),
        ^BOOL(uint32_t flags, NSData *data, NSData *sig, NSError **outErr) {
            (void)flags;
            for (id cand in clientVerifyCandidates) {
                int t = ((int (*)(id, SEL))objc_msgSend)(cand, sel_registerName("type"));
                NSData *pkCheck = ((NSData *(*)(id, SEL))objc_msgSend)(cand, sel_registerName("edPKData"));
                if (t == 2 && pkCheck == nil) {
                    res.clientSawNilEdPKOnSameAcct = true;
                }
                if (t != 2 && pkCheck.length == 32) {
                    res.clientSawValidEdPKOnPaired = true;
                }
                NSError *e = nil;
                BOOL ok = NO;
                if (usePtrVerify) {
                    ok = ((BOOL (*)(id, SEL, const void *, size_t, const void *, size_t, NSError **))objc_msgSend)(
                        cand, sel_registerName("verifySignaturePtr:signatureLen:dataPtr:dataLen:error:"),
                        sig.bytes, sig.length, data.bytes, data.length, &e);
                } else {
                    ok = ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                        cand, sel_registerName("verifySignature:data:error:"), sig, data, &e);
                }
                if (ok) {
                    return YES;
                }
            }
            if (outErr) {
                *outErr = [NSError errorWithDomain:@"RPErrorDomain" code:-6727 userInfo:nil];
            }
            return NO;
        });

    ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setVerifySignatureHandler:"),
        ^BOOL(uint32_t flags, NSData *data, NSData *sig, NSError **outErr) {
            (void)flags;
            for (id cand in serverVerifyCandidates) {
                NSError *e = nil;
                BOOL ok = ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                    cand, sel_registerName("verifySignature:data:error:"), sig, data, &e);
                if (ok) {
                    return YES;
                }
            }
            if (outErr) {
                *outErr = [NSError errorWithDomain:@"RPErrorDomain" code:-6727 userInfo:nil];
            }
            return NO;
        });

    dispatch_semaphore_t clientDone = dispatch_semaphore_create(0);
    dispatch_semaphore_t serverDone = dispatch_semaphore_create(0);
    ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setCompletionHandler:"), ^(NSError *err) {
        res.clientErrCode = err ? (long)err.code : 0;
        dispatch_semaphore_signal(clientDone);
    });
    ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setCompletionHandler:"), ^(NSError *err) {
        res.serverErrCode = err ? (long)err.code : 0;
        dispatch_semaphore_signal(serverDone);
    });

    ((void (*)(id, SEL))objc_msgSend)(server, sel_registerName("activate"));
    ((void (*)(id, SEL))objc_msgSend)(client, sel_registerName("activate"));

    assert(dispatch_semaphore_wait(clientDone, dispatch_time(DISPATCH_TIME_NOW, 2000 * NSEC_PER_MSEC)) == 0);
    if (res.clientErrCode == 0) {
        assert(dispatch_semaphore_wait(serverDone, dispatch_time(DISPATCH_TIME_NOW, 2000 * NSEC_PER_MSEC)) == 0);
    }

    ((void (*)(id, SEL))objc_msgSend)(client, sel_registerName("invalidate"));
    ((void (*)(id, SEL))objc_msgSend)(server, sel_registerName("invalidate"));
    dispatch_sync(q, ^{});
    return res;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(dlopen("/System/Library/PrivateFrameworks/CoreUtils.framework/CoreUtils", RTLD_NOW | RTLD_LOCAL) !=
               nullptr);
        assert(dlopen("/System/Library/PrivateFrameworks/Rapport.framework/Rapport", RTLD_NOW | RTLD_LOCAL) != nullptr);
        assert(dlopen("/System/Library/PrivateFrameworks/IDS.framework/IDS", RTLD_NOW | RTLD_LOCAL) != nullptr);

        const char *mode = (argc >= 2) ? argv[1] : "full";

        if (strcmp(mode, "non_rapportd") == 0) {
            // +load already ran as a non-rapportd executable: DYLD_INSERT_LIBRARIES must be cleared and 0 hooks.
            assert(getenv("DYLD_INSERT_LIBRARIES") == nullptr);
            assert(unixnu_airdrop_compat_hooks_installed_for_testing() == 0);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 0);
            printf("PASS: non_rapportd_isolated\n");
            return 0;
        }

        if (strcmp(mode, "env_disabled") == 0) {
            assert(unixnu_airdrop_compat_hooks_installed_for_testing() == 0);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 0);
            printf("PASS: env_disabled\n");
            return 0;
        }

        // Pre-stub RPClient identity query methods BEFORE installing compat hooks so the real swizzled
        // RPClient IMPs wrap our in-process stub and can be tested end-to-end without XPC.
        {
            Class rpClientCls = objc_getClass("RPClient");
            assert(rpClientCls != Nil);
            Method mFlags = class_getInstanceMethod(rpClientCls, @selector(getIdentitiesWithFlags:completion:));
            assert(mFlags != nullptr);
            IMP flagsStub = imp_implementationWithBlock(
                ^(id _self, unsigned int flags, void (^cb)(NSArray *, NSError *)) {
                    (void)_self;
                    (void)flags;
                    if (cb) {
                        cb(g_cannedRpClientIdentities, nil);
                    }
                });
            method_setImplementation(mFlags, flagsStub);

            Method mNoFlags = class_getInstanceMethod(rpClientCls, @selector(getIdentitiesWithCompletion:));
            if (mNoFlags != nullptr) {
                IMP noFlagsStub = imp_implementationWithBlock(
                    ^(id _self, void (^cb)(NSArray *, NSError *)) {
                        (void)_self;
                        if (cb) {
                            cb(g_cannedRpClientIdentities, nil);
                        }
                    });
                method_setImplementation(mNoFlags, noFlagsStub);
            }
        }

        assert(unixnu_airdrop_compat_is_active_for_testing() == 0);
        assert(unixnu_airdrop_compat_install_for_testing(1) == 1);
        assert(unixnu_airdrop_compat_hooks_installed_for_testing() == 1);
        assert(unixnu_airdrop_compat_is_active_for_testing() == 1);

        // 1. IDSService evaluation unit checks (binary + tri-state)
        {
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(nil) == -1);
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing([[NSObject alloc] init]) == -1);

            MockIDSService *svc = [[MockIDSService alloc] init];
            svc.canSend = NO;
            svc.devices = @[];
            svc.accounts = [NSSet set];
            assert(unixnu_airdrop_compat_evaluate_ids_service_for_testing(svc) == 0);
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(svc) == 0);

            svc.canSend = YES;
            assert(unixnu_airdrop_compat_evaluate_ids_service_for_testing(svc) == 1);
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(svc) == 1);

            svc.canSend = NO;
            svc.devices = @[@"device-1"];
            assert(unixnu_airdrop_compat_evaluate_ids_service_for_testing(svc) == 1);
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(svc) == 1);

            svc.devices = @[];
            MockIDSAccount *inactive = [[MockIDSAccount alloc] init];
            inactive.isActive = NO;
            inactive.canSend = YES;
            inactive.registrationStatus = 5;
            svc.accounts = [NSSet setWithObject:inactive];
            assert(unixnu_airdrop_compat_evaluate_ids_service_for_testing(svc) == 0);
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(svc) == 0);

            MockIDSAccount *regAcc = [[MockIDSAccount alloc] init];
            regAcc.isActive = YES;
            regAcc.canSend = NO;
            regAcc.registrationStatus = 5;
            svc.accounts = [NSSet setWithObject:regAcc];
            assert(unixnu_airdrop_compat_evaluate_ids_service_for_testing(svc) == 1);
            assert(unixnu_airdrop_compat_evaluate_ids_service_tristate_for_testing(svc) == 1);
        }

        id tabletSelf = makeRpIdentity(1);        // Self
        id peerSameAcct = makeRpIdentity(2);      // SameAccountDevice
        id peerFriend = makeRpIdentity(6);        // FriendDevice
        id peerPaired = makeRpIdentity(8);        // PairedDevice
        id peerTemp = makeRpIdentity(10);         // Temporary
        id peerSession = makeRpIdentity(13);      // SessionPaired
        id tabletTempSelf = makeRpIdentity(14);   // TemporarySelf
        id peerAdHoc = makeRpIdentity(15);        // AdHocPairedDevice

        // Outside RPPairing verify, SameAccountDevice edPKData must remain intact.
        NSData *sameAcctPK = ((NSData *(*)(id, SEL))objc_msgSend)(peerSameAcct, sel_registerName("edPKData"));
        assert(sameAcctPK != nil && sameAcctPK.length == 32);

        // 2. RPPairingClient suppresses SameAccountDevice (both verifySignature: and verifySignaturePtr:) -> -6727
        {
            uint32_t supBefore = unixnu_airdrop_compat_suppressed_count_for_testing();
            HandshakeResult r1 = runPairVerify(@"RPPairingClient", @"RemoteMac", @[peerSameAcct], tabletSelf,
                                               peerSameAcct, @[tabletSelf], false, 0);
            assert(r1.clientErrCode == -6727);
            assert(r1.clientSawNilEdPKOnSameAcct);
            assert(unixnu_airdrop_compat_suppressed_count_for_testing() > supBefore);

            HandshakeResult r2 = runPairVerify(@"RPPairingClient", @"RemoteMac", @[peerSameAcct], tabletSelf,
                                               peerSameAcct, @[tabletSelf], true, 0);
            assert(r2.clientErrCode == -6727);
            assert(r2.clientSawNilEdPKOnSameAcct);
        }

        // 3. RPPairingClient passes through ALL non-SameAccountDevice paired types even with SameAccountDevice present
        //    and signs M3 symmetrically with local Ed25519 for Self (type 1) while preserving TemporarySelf (14).
        {
            NSData *localPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(localPK != nil && localPK.length == 32);
            id peerHoldingLocalPK = makeRpVerifyOnly(15, localPK);

            NSArray *pairedTypes = @[peerTemp, peerAdHoc, peerSession, peerFriend, peerPaired];
            for (id paired in pairedTypes) {
                HandshakeResult r = runPairVerify(@"RPPairingClient", @"RemotePeer", @[peerSameAcct, paired],
                                                  tabletSelf, paired, @[peerHoldingLocalPK], false, 0);
                assert(r.clientErrCode == 0);
                assert(r.serverErrCode == 0);
                assert(r.clientSawNilEdPKOnSameAcct);
                assert(r.clientSawValidEdPKOnPaired);
            }

            // RPPairingClient M3 with TemporarySelf (14) must pass through untouched
            NSData *tempSelfPK = ((NSData *(*)(id, SEL))objc_msgSend)(tabletTempSelf, sel_registerName("edPKData"));
            id peerHoldingTempSelf = makeRpVerifyOnly(15, tempSelfPK);
            uint32_t tmpBefore = unixnu_airdrop_compat_temp_self_passthrough_count_for_testing();
            HandshakeResult rTmpClient = runPairVerify(@"RPPairingClient", @"RemotePeer", @[peerSameAcct, peerAdHoc],
                                                       tabletTempSelf, peerAdHoc, @[peerHoldingTempSelf], false, 0);
            assert(rTmpClient.clientErrCode == 0 && rTmpClient.serverErrCode == 0);
            assert(unixnu_airdrop_compat_temp_self_passthrough_count_for_testing() == tmpBefore + 1);
        }

        // 4. RPPairingDistributedActor-* server local Ed25519 signing for Self (type 1) across all 4 sign modes
        {
            NSData *localPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(localPK != nil && localPK.length == 32);
            id localVerifyId = makeRpVerifyOnly(10, localPK);

            for (int signMode = 0; signMode <= 3; ++signMode) {
                uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
                // Remote same-Apple-ID MacBook holding ONLY Tablet's iCloud Self PK fails M2 with -6727
                HandshakeResult rSame = runPairVerify(@"RemoteMacClient", @"RPPairingDistributedActor-81208C95",
                                                      @[tabletSelf], peerSameAcct, tabletSelf, @[peerTemp], false,
                                                      signMode);
                assert(rSame.clientErrCode == -6727);
                assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore + 1);

                // Peer verifying against our local-only Ed25519 public key succeeds M1-M4
                HandshakeResult rLocal = runPairVerify(@"RemotePeerClient", @"RPPairingDistributedActor-81208C95",
                                                       @[localVerifyId], peerTemp, tabletSelf, @[peerTemp], false,
                                                       signMode);
                assert(rLocal.clientErrCode == 0);
                assert(rLocal.serverErrCode == 0);
                assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore + 2);
            }
        }

        // 5. RPPairingDistributedActor-* preserves TemporarySelf (type 14) signatures untouched!
        {
            NSData *tempSelfPK = ((NSData *(*)(id, SEL))objc_msgSend)(tabletTempSelf, sel_registerName("edPKData"));
            assert(tempSelfPK != nil && tempSelfPK.length == 32);
            id peerHoldingTempSelf = makeRpVerifyOnly(10, tempSelfPK);

            for (int signMode = 0; signMode <= 3; ++signMode) {
                uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
                uint32_t tmpBefore = unixnu_airdrop_compat_temp_self_passthrough_count_for_testing();
                HandshakeResult r = runPairVerify(@"RemotePeerClient", @"RPPairingDistributedActor-TEMP14",
                                                  @[peerHoldingTempSelf], peerTemp, tabletTempSelf, @[peerTemp], false,
                                                  signMode);
                assert(r.clientErrCode == 0);
                assert(r.serverErrCode == 0);
                assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore);
                assert(unixnu_airdrop_compat_temp_self_passthrough_count_for_testing() == tmpBefore + 1);
            }
        }

        // 5b. Defect #3 regression: origSign returning nil + error must NEVER forge a signature!
        {
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
            Class cuSessCls = objc_getClass("CUPairingSession");
            dispatch_queue_t q = dispatch_queue_create("org.unixnu.test.signerr", DISPATCH_QUEUE_SERIAL);
            id client = [[cuSessCls alloc] init];
            id server = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(client, sel_registerName("setSessionType:"), 3u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(server, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(client, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(server, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setLabel:"), @"RemoteMac");
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setLabel:"),
                                                  @"RPPairingDistributedActor-SIGNFAIL");
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("receivedData:"), d); });
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("receivedData:"), d); });
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f; (void)d;
                    if (outErr) {
                        *outErr = [NSError errorWithDomain:NSOSStatusErrorDomain code:-6742 userInfo:nil];
                    }
                    return nil;
                });
            __block long cliErr = 0;
            dispatch_semaphore_t cliDone = dispatch_semaphore_create(0);
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setCompletionHandler:"), ^(NSError *e) { (void)e; });
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setCompletionHandler:"), ^(NSError *e) {
                cliErr = e ? (long)e.code : 0;
                dispatch_semaphore_signal(cliDone);
            });
            ((void (*)(id, SEL))objc_msgSend)(server, sel_registerName("activate"));
            // Also directly verify wrapped signDataHandler preserves nil return & exact -6742 error
            id wrappedS = ((id (*)(id, SEL))objc_msgSend)(server, sel_registerName("signDataHandler"));
            NSError *directErr = nil;
            NSData *directSig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(
                4u, [@"fail-check" dataUsingEncoding:NSUTF8StringEncoding], &directErr);
            assert(directSig == nil);
            assert(directErr != nil && directErr.code == -6742);
            // Live handshake: server sends TLV error M2 -> client fails (must NOT succeed with a forged sig)
            ((void (*)(id, SEL))objc_msgSend)(client, sel_registerName("activate"));
            assert(dispatch_semaphore_wait(cliDone, dispatch_time(DISPATCH_TIME_NOW, 2000 * NSEC_PER_MSEC)) == 0);
            assert(cliErr != 0);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore);
            ((void (*)(id, SEL))objc_msgSend)(client, sel_registerName("invalidate"));
            ((void (*)(id, SEL))objc_msgSend)(server, sel_registerName("invalidate"));
            dispatch_sync(q, ^{});
        }

        // 5c. Defect #4 regressions:
        //   (a) Reading [tabletSelf edPKData] then signing from cached raw Self SK must STILL substitute local Ed25519!
        //   (b) Signing with TemporarySelf (14) then reading [tabletSelf edPKData] must STILL preserve TempSelfPassthrough!
        {
            NSData *rawSelfPK = ((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edPKData"));
            NSData *rawSelfSK = ((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edSKData"));
            NSData *localPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            NSData *tempSelfPK = ((NSData *(*)(id, SEL))objc_msgSend)(tabletTempSelf, sel_registerName("edPKData"));
            id localVerifyId = makeRpVerifyOnly(10, localPK);
            id tempVerifyId = makeRpVerifyOnly(10, tempSelfPK);

            // Subcase (a)
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
            Class cuSessCls = objc_getClass("CUPairingSession");
            dispatch_queue_t q = dispatch_queue_create("org.unixnu.test.pkonly", DISPATCH_QUEUE_SERIAL);
            id client = [[cuSessCls alloc] init];
            id server = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(client, sel_registerName("setSessionType:"), 3u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(server, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(client, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(server, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setLabel:"), @"RemotePeer");
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setLabel:"),
                                                  @"RPPairingDistributedActor-PKONLY");
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("receivedData:"), d); });
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("receivedData:"), d); });
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    // Read edPKData on Self (1), then sign with cached raw Self keypair (never touching edSKData/signData)
                    (void)((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edPKData"));
                    Class cuIdCls = objc_getClass("CUPairingIdentity");
                    id tmp = [[cuIdCls alloc] init];
                    ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"), rawSelfPK);
                    ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"), rawSelfSK);
                    return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                        tmp, sel_registerName("signData:error:"), d, outErr);
                });
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setVerifySignatureHandler:"),
                ^BOOL(uint32_t f, NSData *d, NSData *s, NSError **outErr) {
                    (void)f;
                    return ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                        localVerifyId, sel_registerName("verifySignature:data:error:"), s, d, outErr);
                });
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                        peerTemp, sel_registerName("signData:error:"), d, outErr);
                });
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setVerifySignatureHandler:"),
                ^BOOL(uint32_t f, NSData *d, NSData *s, NSError **outErr) {
                    (void)f;
                    return ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                        peerTemp, sel_registerName("verifySignature:data:error:"), s, d, outErr);
                });
            __block long cErr = -1, sErr = -1;
            dispatch_semaphore_t done = dispatch_semaphore_create(0);
            __block int cnt = 0;
            ((void (*)(id, SEL, id))objc_msgSend)(client, sel_registerName("setCompletionHandler:"), ^(NSError *e) {
                cErr = e ? (long)e.code : 0;
                if (++cnt == 2) dispatch_semaphore_signal(done);
            });
            ((void (*)(id, SEL, id))objc_msgSend)(server, sel_registerName("setCompletionHandler:"), ^(NSError *e) {
                sErr = e ? (long)e.code : 0;
                if (++cnt == 2) dispatch_semaphore_signal(done);
            });
            ((void (*)(id, SEL))objc_msgSend)(server, sel_registerName("activate"));
            ((void (*)(id, SEL))objc_msgSend)(client, sel_registerName("activate"));
            assert(dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2000 * NSEC_PER_MSEC)) == 0);
            assert(cErr == 0 && sErr == 0);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore + 1);
            ((void (*)(id, SEL))objc_msgSend)(client, sel_registerName("invalidate"));
            ((void (*)(id, SEL))objc_msgSend)(server, sel_registerName("invalidate"));
            dispatch_sync(q, ^{});

            // Subcase (b): TemporarySelf sign followed by [tabletSelf edPKData] read preserves TempSelfPassthrough
            uint32_t srvBeforeB = unixnu_airdrop_compat_server_sign_count_for_testing();
            uint32_t tmpBeforeB = unixnu_airdrop_compat_temp_self_passthrough_count_for_testing();
            id clientB = [[cuSessCls alloc] init];
            id serverB = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(clientB, sel_registerName("setSessionType:"), 3u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(serverB, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(clientB, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(serverB, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("setLabel:"), @"RemotePeerB");
            ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("setLabel:"),
                                                  @"RPPairingDistributedActor-TEMPPK");
            ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("receivedData:"), d); });
            ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("receivedData:"), d); });
            ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    NSData *sig = ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                        tabletTempSelf, sel_registerName("signData:error:"), d, outErr);
                    // Subsequent edPKData read on Self must NOT clobber TempSelfPassthrough!
                    (void)((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edPKData"));
                    return sig;
                });
            ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("setVerifySignatureHandler:"),
                ^BOOL(uint32_t f, NSData *d, NSData *s, NSError **outErr) {
                    (void)f;
                    return ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                        tempVerifyId, sel_registerName("verifySignature:data:error:"), s, d, outErr);
                });
            ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                        peerTemp, sel_registerName("signData:error:"), d, outErr);
                });
            ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("setVerifySignatureHandler:"),
                ^BOOL(uint32_t f, NSData *d, NSData *s, NSError **outErr) {
                    (void)f;
                    return ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                        peerTemp, sel_registerName("verifySignature:data:error:"), s, d, outErr);
                });
            __block long cErrB = -1, sErrB = -1;
            dispatch_semaphore_t doneB = dispatch_semaphore_create(0);
            __block int cntB = 0;
            ((void (*)(id, SEL, id))objc_msgSend)(clientB, sel_registerName("setCompletionHandler:"), ^(NSError *e) {
                cErrB = e ? (long)e.code : 0;
                if (++cntB == 2) dispatch_semaphore_signal(doneB);
            });
            ((void (*)(id, SEL, id))objc_msgSend)(serverB, sel_registerName("setCompletionHandler:"), ^(NSError *e) {
                sErrB = e ? (long)e.code : 0;
                if (++cntB == 2) dispatch_semaphore_signal(doneB);
            });
            ((void (*)(id, SEL))objc_msgSend)(serverB, sel_registerName("activate"));
            ((void (*)(id, SEL))objc_msgSend)(clientB, sel_registerName("activate"));
            assert(dispatch_semaphore_wait(doneB, dispatch_time(DISPATCH_TIME_NOW, 2000 * NSEC_PER_MSEC)) == 0);
            assert(cErrB == 0 && sErrB == 0);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBeforeB);
            assert(unixnu_airdrop_compat_temp_self_passthrough_count_for_testing() == tmpBeforeB + 1);
            ((void (*)(id, SEL))objc_msgSend)(clientB, sel_registerName("invalidate"));
            ((void (*)(id, SEL))objc_msgSend)(serverB, sel_registerName("invalidate"));
            dispatch_sync(q, ^{});
        }

        // 5d. Exception-safety regression: ObjC @throw inside verifySignatureHandler & signDataHandler must unwind RAII TLS!
        {
            Class cuSessCls = objc_getClass("CUPairingSession");
            id s1 = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(s1, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(s1, sel_registerName("setLabel:"), @"RPPairingDistributedActor-THROW");
            ((void (*)(id, SEL, id))objc_msgSend)(s1, sel_registerName("setVerifySignatureHandler:"),
                ^BOOL(uint32_t f, NSData *d, NSData *s, NSError **e) {
                    (void)f; (void)d; (void)s; (void)e;
                    @throw [NSException exceptionWithName:@"TestVerifyThrow" reason:@"raii" userInfo:nil];
                });
            ((void (*)(id, SEL, id))objc_msgSend)(s1, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **e) {
                    (void)f; (void)d; (void)e;
                    @throw [NSException exceptionWithName:@"TestSignThrow" reason:@"raii" userInfo:nil];
                });
            // Activate wraps both blocks; then invoke the wrapped blocks directly inside @try/@catch.
            ((void (*)(id, SEL))objc_msgSend)(s1, sel_registerName("activate"));
            id wrappedV = ((id (*)(id, SEL))objc_msgSend)(s1, sel_registerName("verifySignatureHandler"));
            id wrappedS = ((id (*)(id, SEL))objc_msgSend)(s1, sel_registerName("signDataHandler"));
            BOOL caughtV = NO;
            @try {
                ((BOOL (^)(uint32_t, NSData *, NSData *, NSError **))wrappedV)(0, [NSData data], [NSData data], nullptr);
            } @catch (NSException *ex) {
                caughtV = [ex.name isEqualToString:@"TestVerifyThrow"];
            }
            assert(caughtV);
            BOOL caughtS = NO;
            @try {
                NSData *msg = [@"throw-test" dataUsingEncoding:NSUTF8StringEncoding];
                (void)((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(0, msg, nullptr);
            } @catch (NSException *ex) {
                caughtS = [ex.name isEqualToString:@"TestSignThrow"];
            }
            assert(caughtS);
            ((void (*)(id, SEL))objc_msgSend)(s1, sel_registerName("invalidate"));

            // Verify zero leaked TLS depth: SameAccountDevice edPKData & Self signData behave natively!
            NSData *pkAfter = ((NSData *(*)(id, SEL))objc_msgSend)(peerSameAcct, sel_registerName("edPKData"));
            assert(pkAfter != nil && pkAfter.length == 32);
            NSData *probeData = [@"post-throw-check" dataUsingEncoding:NSUTF8StringEncoding];
            NSError *sigErr = nil;
            NSData *selfSig = ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                tabletSelf, sel_registerName("signData:error:"), probeData, &sigErr);
            assert(selfSig != nil && selfSig.length == 64 && sigErr == nil);
            BOOL selfOk = ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                tabletSelf, sel_registerName("verifySignature:data:error:"), selfSig, probeData, &sigErr);
            assert(selfOk == YES);
        }

        // 5e. End-to-end 2-round Same-Apple-ID lifecycle via RPClient getIdentities:
        //   - Round 1 (unpaired): MacBook holding only iCloud Self PK fails M2 with -6727 -> triggers 6-digit Code;
        //   - 6-digit Code: Tablet RPPairing returns RPClient-fetched Self PK -> MacBook saves it as AdHocPairedDevice;
        //   - Round 2 (post-pairing, 2nd+ send): BOTH MacBook -> Tablet (PairVerifyServer M2) AND Tablet -> MacBook
        //     (PairVerifyClient M3) succeed without re-entering 6-digit Code, while public-only Self never leaks SK,
        //     TemporarySelf (14) stays untouched, and in-process CLinkCnx-* Self stays iCloud-original.
        {
            NSData *localPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(localPK != nil && localPK.length == 32);

            id xpcSelfCopy = makeRpIdentity(1);       // fresh XPC-decoded copy with PK + SK
            NSData *origIcloudSelfPK = [((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfCopy, sel_registerName("edPKData")) copy];
            NSData *origIcloudSelfSK = [((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfCopy, sel_registerName("edSKData")) copy];
            id xpcSelfPubOnly = makeRpVerifyOnly(1, origIcloudSelfPK);  // edSKData == nil
            id xpcTempSelf = makeRpIdentity(14);
            NSData *origTempSelfPK = [((NSData *(*)(id, SEL))objc_msgSend)(xpcTempSelf, sel_registerName("edPKData")) copy];
            id xpcPeerSameAcct = makeRpVerifyOnly(2, sameAcctPK);

            uint32_t subBefore = unixnu_airdrop_compat_rpclient_self_substituted_count_for_testing();
            NSArray *input = @[xpcSelfCopy, xpcSelfPubOnly, xpcTempSelf, xpcPeerSameAcct];
            NSArray *returned = unixnu_airdrop_compat_rewrite_rpclient_identities_for_testing(input, 0x1u);
            assert(returned != nil && returned.count == 4);
            assert(unixnu_airdrop_compat_rpclient_self_substituted_count_for_testing() == subBefore + 2);

            // Original caller objects must NEVER be mutated in-place!
            assert([((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfCopy, sel_registerName("edPKData")) isEqualToData:origIcloudSelfPK]);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfCopy, sel_registerName("edSKData")) isEqualToData:origIcloudSelfSK]);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfPubOnly, sel_registerName("edPKData")) isEqualToData:origIcloudSelfPK]);
            assert(((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfPubOnly, sel_registerName("edSKData")) == nil);

            id rewrittenSelfCopy = returned[0];
            id rewrittenSelfPubOnly = returned[1];
            assert(rewrittenSelfCopy != xpcSelfCopy);
            assert(rewrittenSelfPubOnly != xpcSelfPubOnly);

            // Cloned Self copy has localPK + localSK; public-only Self has localPK and nil SK (no SK leak!).
            NSData *rewrittenPK = ((NSData *(*)(id, SEL))objc_msgSend)(rewrittenSelfCopy, sel_registerName("edPKData"));
            NSData *rewrittenSK = ((NSData *(*)(id, SEL))objc_msgSend)(rewrittenSelfCopy, sel_registerName("edSKData"));
            assert([rewrittenPK isEqualToData:localPK]);
            assert(rewrittenSK != nil && rewrittenSK.length == 32 && ![rewrittenSK isEqualToData:origIcloudSelfSK]);

            NSData *pubOnlyPK = ((NSData *(*)(id, SEL))objc_msgSend)(rewrittenSelfPubOnly, sel_registerName("edPKData"));
            NSData *pubOnlySK = ((NSData *(*)(id, SEL))objc_msgSend)(rewrittenSelfPubOnly, sel_registerName("edSKData"));
            assert([pubOnlyPK isEqualToData:localPK]);
            assert(pubOnlySK == nil);

            // TemporarySelf (14) and SameAccountDevice (2) must remain untouched; TempSelf PK recorded for fallback.
            NSData *tempPKAfter = ((NSData *(*)(id, SEL))objc_msgSend)(returned[2], sel_registerName("edPKData"));
            assert([tempPKAfter isEqualToData:origTempSelfPK]);
            NSData *samePKAfter = ((NSData *(*)(id, SEL))objc_msgSend)(returned[3], sel_registerName("edPKData"));
            assert([samePKAfter isEqualToData:sameAcctPK]);

            // Round 1 (unpaired MacBook -> Tablet): MacBook holds only Tablet's iCloud Self -> -6727
            id macHoldingOldIcloudSelf = makeRpVerifyOnly(2, origIcloudSelfPK);
            HandshakeResult rPre = runPairVerify(@"RemoteMacClient", @"RPPairingDistributedActor-R1",
                                                 @[macHoldingOldIcloudSelf], peerSameAcct, rewrittenSelfCopy, @[peerAdHoc],
                                                 false, 0);
            assert(rPre.clientErrCode == -6727);

            // 6-digit Code succeeds: MacBook saves rewrittenPK (from rewrittenSelfCopy) as AdHocPairedDevice!
            id macSavedAdHocForTablet = makeRpVerifyOnly(15, rewrittenPK);

            // Round 2a (2nd+ send MacBook -> Tablet): PairVerifyServer M2 matches macSavedAdHocForTablet!
            HandshakeResult r2MacToTab = runPairVerify(@"RemoteMacClient", @"RPPairingDistributedActor-R2",
                                                       @[macHoldingOldIcloudSelf, macSavedAdHocForTablet], peerAdHoc,
                                                       rewrittenSelfCopy, @[peerSameAcct, peerAdHoc], false, 0);
            assert(r2MacToTab.clientErrCode == 0 && r2MacToTab.serverErrCode == 0);

            // Round 2b (2nd+ send Tablet -> MacBook): PairVerifyClient skips SameAccount, verifies peerAdHoc M2,
            // and signs M3 with localSK matching macSavedAdHocForTablet!
            HandshakeResult r2TabToMac = runPairVerify(@"RPPairingClient", @"RemoteMacServer",
                                                       @[peerSameAcct, peerAdHoc], rewrittenSelfCopy, peerAdHoc,
                                                       @[macHoldingOldIcloudSelf, macSavedAdHocForTablet], false, 0);
            assert(r2TabToMac.clientErrCode == 0 && r2TabToMac.serverErrCode == 0);

            // Round 2c: Also verify real in-process tabletSelf (never passed through RPClient) stays untouched for CLinkCnx-*
            HandshakeResult rClinkIntact = runPairVerify(@"CLinkCnx-777", @"CLinkCnx-778", @[peerSameAcct],
                                                         tabletSelf, peerSameAcct, @[tabletSelf], false, 0);
            assert(rClinkIntact.clientErrCode == 0 && rClinkIntact.serverErrCode == 0);

            // Stand-down check: when IDS is registered, RPClient rewrite must be a complete no-op.
            id xpcSelfWhenIdsOn = makeRpIdentity(1);
            NSData *idsOnOrigPK = [((NSData *(*)(id, SEL))objc_msgSend)(xpcSelfWhenIdsOn, sel_registerName("edPKData")) copy];
            unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(1);
            NSArray *idsOnOut = unixnu_airdrop_compat_rewrite_rpclient_identities_for_testing(@[xpcSelfWhenIdsOn], 0x1u);
            unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(0);
            NSData *idsOnPKAfter = ((NSData *(*)(id, SEL))objc_msgSend)(idsOnOut.firstObject, sel_registerName("edPKData"));
            assert([idsOnPKAfter isEqualToData:idsOnOrigPK]);
        }

        // 6. Key file persistence, 0600 permissions, corruption recovery, and read-only path fallback
        {
            const char *keyPath = getenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH");
            assert(keyPath != nullptr && keyPath[0] != '\0');
            NSData *pk1 = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(pk1 != nil && pk1.length == 32);

            struct stat st;
            assert(stat(keyPath, &st) == 0);
            assert((st.st_mode & 0777) == 0600);
            assert(st.st_size == 72);

            // Reset in-memory cache and reload from disk -> must return identical key
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *pk2 = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert([pk1 isEqualToData:pk2]);

            // Corrupt key file -> must regenerate valid new keypair cleanly
            FILE *fp = fopen(keyPath, "wb");
            assert(fp != nullptr);
            const char junk[16] = "BADKEYCORRUPTED";
            fwrite(junk, 1, sizeof(junk), fp);
            fclose(fp);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *pk3 = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(pk3 != nil && pk3.length == 32);
            assert(![pk3 isEqualToData:pk1]);
            assert(stat(keyPath, &st) == 0 && st.st_size == 72 && (st.st_mode & 0777) == 0600);

            // Unwritable path -> graceful in-memory fallback without crashing
            std::string savedPath(keyPath);
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", "/dev/null/impossible/ed25519.key", 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *pkMem = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(pkMem != nil && pkMem.length == 32);
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", savedPath.c_str(), 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
        }

        // 7. CLinkCnx-* (AirPlay / CompanionLink) and PairSetup (sessionType=1) 100% untouched
        {
            uint32_t scopedBefore = unixnu_airdrop_compat_scoped_sessions_count_for_testing();
            uint32_t supBefore = unixnu_airdrop_compat_suppressed_count_for_testing();
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();

            HandshakeResult rClink = runPairVerify(@"CLinkCnx-2830", @"CLinkCnx-2831", @[peerSameAcct], tabletSelf,
                                                   peerSameAcct, @[tabletSelf], false, 0);
            assert(rClink.clientErrCode == 0);
            assert(rClink.serverErrCode == 0);
            assert(!rClink.clientSawNilEdPKOnSameAcct);
            assert(unixnu_airdrop_compat_scoped_sessions_count_for_testing() == scopedBefore);
            assert(unixnu_airdrop_compat_suppressed_count_for_testing() == supBefore);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore);

            // PairSetupClient (sessionType=1) with label RPPairingClient must NOT be wrapped
            Class cuSessCls = objc_getClass("CUPairingSession");
            dispatch_queue_t q = dispatch_queue_create("org.unixnu.test.ps", DISPATCH_QUEUE_SERIAL);
            id ps = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, id))objc_msgSend)(ps, sel_registerName("setDispatchQueue:"), q);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(ps, sel_registerName("setSessionType:"), 1u);
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(ps, sel_registerName("setFlags:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(ps, sel_registerName("setLabel:"), @"RPPairingClient");
            ((void (*)(id, SEL, id))objc_msgSend)(ps, sel_registerName("setSendDataHandler:"),
                ^(unsigned int f, NSData *d) { (void)f; (void)d; });
            ((void (*)(id, SEL, id))objc_msgSend)(ps, sel_registerName("setCompletionHandler:"),
                ^(NSError *e) { (void)e; });
            ((void (*)(id, SEL))objc_msgSend)(ps, sel_registerName("activate"));
            ((void (*)(id, SEL))objc_msgSend)(ps, sel_registerName("invalidate"));
            dispatch_sync(q, ^{});
            assert(unixnu_airdrop_compat_scoped_sessions_count_for_testing() == scopedBefore);
        }

        // 8. Concurrent RPPairingClient + CLinkCnx-* stress test under ASan/UBSan
        {
            dispatch_group_t grp = dispatch_group_create();
            dispatch_queue_t qA = dispatch_queue_create("org.unixnu.test.concA", DISPATCH_QUEUE_CONCURRENT);
            dispatch_queue_t qB = dispatch_queue_create("org.unixnu.test.concB", DISPATCH_QUEUE_CONCURRENT);
            for (int i = 0; i < 16; ++i) {
                dispatch_group_async(grp, qA, ^{
                    @autoreleasepool {
                        HandshakeResult r = runPairVerify(@"RPPairingClient", @"RemoteMac", @[peerSameAcct],
                                                          tabletSelf, peerSameAcct, @[tabletSelf], false, 0);
                        assert(r.clientErrCode == -6727);
                    }
                });
                dispatch_group_async(grp, qB, ^{
                    @autoreleasepool {
                        HandshakeResult r = runPairVerify(@"CLinkCnx-9000", @"CLinkCnx-9001", @[peerSameAcct],
                                                          tabletSelf, peerSameAcct, @[tabletSelf], false, 0);
                        assert(r.clientErrCode == 0 && r.serverErrCode == 0);
                    }
                });
            }
            assert(dispatch_group_wait(grp, dispatch_time(DISPATCH_TIME_NOW, 10LL * NSEC_PER_SEC)) == 0);
        }

        // 9. Live IDS registered stand-down & live preference kill-switch
        {
            unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(1);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 0);
            HandshakeResult rIdsOn = runPairVerify(@"RPPairingClient", @"RPPairingDistributedActor-IDSON",
                                                   @[peerSameAcct], tabletSelf, peerSameAcct, @[tabletSelf], false, 0);
            assert(rIdsOn.clientErrCode == 0 && rIdsOn.serverErrCode == 0);

            unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(0);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 1);

            const char *prefDom = getenv("UNIXNU_AIRDROP_COMPAT_PREF_DOMAIN");
            assert(prefDom != nullptr && prefDom[0] != '\0');
            CFStringRef domRef = CFStringCreateWithCString(kCFAllocatorDefault, prefDom, kCFStringEncodingUTF8);
            CFPreferencesSetAppValue(CFSTR("UnixnuAirdropCompatDisabled"), kCFBooleanTrue, domRef);
            CFPreferencesAppSynchronize(domRef);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 0);
            HandshakeResult rPrefOff = runPairVerify(@"RPPairingClient", @"RPPairingDistributedActor-PREFOFF",
                                                     @[peerSameAcct], tabletSelf, peerSameAcct, @[tabletSelf], false,
                                                     0);
            assert(rPrefOff.clientErrCode == 0 && rPrefOff.serverErrCode == 0);

            CFPreferencesSetAppValue(CFSTR("UnixnuAirdropCompatDisabled"), nullptr, domRef);
            CFPreferencesAppSynchronize(domRef);
            CFRelease(domRef);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 1);
        }

        // 10. Real swizzled RPClient scoping & immutability (OPEN #1 / D5 regression)
        {
            Class rpClientCls = objc_getClass("RPClient");
            NSData *localPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            id sharedSelf = makeRpIdentity(1);
            NSData *origPK = [((NSData *(*)(id, SEL))objc_msgSend)(sharedSelf, sel_registerName("edPKData")) copy];
            NSData *origSK = [((NSData *(*)(id, SEL))objc_msgSend)(sharedSelf, sel_registerName("edSKData")) copy];
            g_cannedRpClientIdentities = @[sharedSelf];

            // 10a. Scoped RPPairing queue (com.apple.rapport.pairingdaemon) rewrites a clone, never mutating sharedSelf,
            //      preserves metadata (identifier/idsDeviceID/accountID), and handles KVO-observed RPIdentity (OPEN-4).
            if ([sharedSelf respondsToSelector:@selector(setIdentifier:)]) {
                ((void (*)(id, SEL, id))objc_msgSend)(sharedSelf, sel_registerName("setIdentifier:"), @"self-id-001");
            }
            if ([sharedSelf respondsToSelector:@selector(setIdsDeviceID:)]) {
                ((void (*)(id, SEL, id))objc_msgSend)(sharedSelf, sel_registerName("setIdsDeviceID:"), @"ids-dev-001");
            }
            if ([sharedSelf respondsToSelector:@selector(setAccountID:)]) {
                ((void (*)(id, SEL, id))objc_msgSend)(sharedSelf, sel_registerName("setAccountID:"), @"acct-001");
            }
            DummyKVOObserver *kvoObs = [[DummyKVOObserver alloc] init];
            [sharedSelf addObserver:kvoObs forKeyPath:@"identifier" options:0 context:nullptr];

            id pairingClient = [[rpClientCls alloc] init];
            dispatch_queue_t pairingQ = dispatch_queue_create("com.apple.rapport.pairingdaemon", DISPATCH_QUEUE_SERIAL);
            ((void (*)(id, SEL, id))objc_msgSend)(pairingClient, sel_registerName("setDispatchQueue:"), pairingQ);
            __block id pairingOut = nil;
            __block id nestedPairingOut = nil;
            ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                pairingClient, sel_registerName("getIdentitiesWithFlags:completion:"), 0x1u,
                ^(NSArray *ids, NSError *err) {
                    assert(err == nil && ids.count == 1);
                    pairingOut = ids.firstObject;
                    // Nested synchronous query inside completion must also be rewritten (D2).
                    ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                        pairingClient, sel_registerName("getIdentitiesWithFlags:completion:"), 0x0u,
                        ^(NSArray *nestedIds, NSError *nestedErr) {
                            assert(nestedErr == nil && nestedIds.count == 1);
                            nestedPairingOut = nestedIds.firstObject;
                        });
                });
            [sharedSelf removeObserver:kvoObs forKeyPath:@"identifier"];
            assert(pairingOut != nil && pairingOut != sharedSelf);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(pairingOut, sel_registerName("edPKData")) isEqualToData:localPK]);
            if ([pairingOut respondsToSelector:@selector(identifier)]) {
                assert([((id (*)(id, SEL))objc_msgSend)(pairingOut, sel_registerName("identifier")) isEqualToString:@"self-id-001"]);
            }
            if ([pairingOut respondsToSelector:@selector(idsDeviceID)]) {
                assert([((id (*)(id, SEL))objc_msgSend)(pairingOut, sel_registerName("idsDeviceID")) isEqualToString:@"ids-dev-001"]);
            }
            if ([pairingOut respondsToSelector:@selector(accountID)]) {
                assert([((id (*)(id, SEL))objc_msgSend)(pairingOut, sel_registerName("accountID")) isEqualToString:@"acct-001"]);
            }
            assert(nestedPairingOut != nil && nestedPairingOut != sharedSelf);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(nestedPairingOut, sel_registerName("edPKData")) isEqualToData:localPK]);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(sharedSelf, sel_registerName("edPKData")) isEqualToData:origPK]);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(sharedSelf, sel_registerName("edSKData")) isEqualToData:origSK]);

            // 10a-extra. Additional allowlisted RPPairing queue labels also rewrite cloned Self cleanly.
            const char *extraAllowedLabels[] = {
                "com.apple.rapport.RPPairingSession",
                "com.apple.rapport.PairingReceiverController",
            };
            for (const char *lbl : extraAllowedLabels) {
                id c = [[rpClientCls alloc] init];
                dispatch_queue_t q = dispatch_queue_create(lbl, DISPATCH_QUEUE_SERIAL);
                ((void (*)(id, SEL, id))objc_msgSend)(c, sel_registerName("setDispatchQueue:"), q);
                __block id outObj = nil;
                ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                    c, sel_registerName("getIdentitiesWithFlags:completion:"), 0x1u,
                    ^(NSArray *ids, NSError *err) {
                        assert(err == nil && ids.count == 1);
                        outObj = ids.firstObject;
                    });
                assert(outObj != nil && outObj != sharedSelf);
                assert([((NSData *(*)(id, SEL))objc_msgSend)(outObj, sel_registerName("edPKData")) isEqualToData:localPK]);
            }

            // 10b. Scoped RPPairing queue with non-Self flags (0x2) stays untouched, AND a nested synchronous
            //      scoped Self query (0x1) launched from inside that completion STILL rewrites (OPEN-2).
            __block id nonSelfFlagsOut = nil;
            __block id nestedFromNonSelfOut = nil;
            ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                pairingClient, sel_registerName("getIdentitiesWithFlags:completion:"), 0x2u,
                ^(NSArray *ids, NSError *err) {
                    assert(err == nil && ids.count == 1);
                    nonSelfFlagsOut = ids.firstObject;
                    ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                        pairingClient, sel_registerName("getIdentitiesWithFlags:completion:"), 0x1u,
                        ^(NSArray *nestedIds, NSError *nestedErr) {
                            assert(nestedErr == nil && nestedIds.count == 1);
                            nestedFromNonSelfOut = nestedIds.firstObject;
                        });
                });
            assert(nonSelfFlagsOut == sharedSelf);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(nonSelfFlagsOut, sel_registerName("edPKData")) isEqualToData:origPK]);
            assert(nestedFromNonSelfOut != nil && nestedFromNonSelfOut != sharedSelf);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(nestedFromNonSelfOut, sel_registerName("edPKData")) isEqualToData:localPK]);

            // 10c. Scoped RPPairing queue via getIdentitiesWithCompletion: also rewrites clone safely.
            if ([pairingClient respondsToSelector:@selector(getIdentitiesWithCompletion:)]) {
                __block id noFlagsOut = nil;
                ((void (*)(id, SEL, id))objc_msgSend)(
                    pairingClient, sel_registerName("getIdentitiesWithCompletion:"),
                    ^(NSArray *ids, NSError *err) {
                        assert(err == nil && ids.count == 1);
                        noFlagsOut = ids.firstObject;
                    });
                assert(noFlagsOut != nil && noFlagsOut != sharedSelf);
                assert([((NSData *(*)(id, SEL))objc_msgSend)(noFlagsOut, sel_registerName("edPKData")) isEqualToData:localPK]);
                assert([((NSData *(*)(id, SEL))objc_msgSend)(sharedSelf, sel_registerName("edPKData")) isEqualToData:origPK]);
            }

            // 10d. Non-pairing RPClient callers MUST remain 100% untouched!
            const char *nonPairingLabels[] = {
                "com.apple.rapport.identitySyncService.RPClient",
                "com.apple.rapport.RPDaemonQueue",
                "CLinkCnx-2830",
                "org.example.unrelated",
            };
            for (const char *lbl : nonPairingLabels) {
                id otherClient = [[rpClientCls alloc] init];
                dispatch_queue_t otherQ = dispatch_queue_create(lbl, DISPATCH_QUEUE_SERIAL);
                ((void (*)(id, SEL, id))objc_msgSend)(otherClient, sel_registerName("setDispatchQueue:"), otherQ);
                __block id otherOut = nil;
                ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                    otherClient, sel_registerName("getIdentitiesWithFlags:completion:"), 0x1u,
                    ^(NSArray *ids, NSError *err) {
                        assert(err == nil && ids.count == 1);
                        otherOut = ids.firstObject;
                    });
                assert(otherOut == sharedSelf);
                assert([((NSData *(*)(id, SEL))objc_msgSend)(otherOut, sel_registerName("edPKData")) isEqualToData:origPK]);
                assert([((NSData *(*)(id, SEL))objc_msgSend)(otherOut, sel_registerName("edSKData")) isEqualToData:origSK]);
            }

            // 10e. Default-queue RPClient (com.apple.main-thread) also stays untouched.
            id defaultClient = [[rpClientCls alloc] init];
            __block id defaultOut = nil;
            ((void (*)(id, SEL, unsigned int, id))objc_msgSend)(
                defaultClient, sel_registerName("getIdentitiesWithFlags:completion:"), 0x1u,
                ^(NSArray *ids, NSError *err) {
                    assert(err == nil && ids.count == 1);
                    defaultOut = ids.firstObject;
                });
            assert(defaultOut == sharedSelf);
            assert([((NSData *(*)(id, SEL))objc_msgSend)(defaultOut, sel_registerName("edPKData")) isEqualToData:origPK]);
            g_cannedRpClientIdentities = nil;
        }

        // 11. Atomic hook installation rollback (OPEN #2 / D3 regression)
        {
            MockPartialInstallTarget *probe = [[MockPartialInstallTarget alloc] init];
            assert([probe existingProbe] == 42);
            int installed = unixnu_airdrop_compat_test_atomic_patch_rollback_for_testing(
                [MockPartialInstallTarget class], @selector(existingProbe),
                sel_registerName("nonExistentRequiredSelector:"),
                reinterpret_cast<IMP>(fakePartialInstallImp));
            assert(installed == 0);
            assert([probe existingProbe] == 42);
        }

        // 12. Non-stale IDSService refresh & fallback recovery after failure or weak-ref loss (OPEN #3 / D2 regression)
        {
            g_fallbackFactoryCalls = 0;
            g_fallbackSvc1 = [[MockIDSService alloc] init];
            g_fallbackSvc1.canSend = NO;
            g_fallbackSvc1.devices = @[];
            g_fallbackSvc1.accounts = [NSSet set];

            g_fallbackSvc2 = [[MockIDSService alloc] init];
            g_fallbackSvc2.canSend = NO;
            g_fallbackSvc2.devices = @[];
            g_fallbackSvc2.accounts = [NSSet set];

            g_fallbackUnavailableObj = [[NSObject alloc] init];

            unixnu_airdrop_compat_set_ids_fallback_factory_for_testing(testIdsFallbackFactory);
            unixnu_airdrop_compat_clear_ids_override_for_testing();

            // Attempt 1: fallback factory fails (returns nil) — must NOT permanently latch!
            unixnu_airdrop_compat_refresh_ids_sync_for_testing();
            assert(g_fallbackFactoryCalls == 1);

            // Attempt 2: fallback factory succeeds with unregistered fallbackSvc1 -> active == 1.
            unixnu_airdrop_compat_refresh_ids_sync_for_testing();
            assert(g_fallbackFactoryCalls == 2);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 1);

            // Flip fallbackSvc1 to registered -> refresh detects live change -> active == 0.
            g_fallbackSvc1.canSend = YES;
            unixnu_airdrop_compat_refresh_ids_sync_for_testing();
            assert(unixnu_airdrop_compat_is_active_for_testing() == 0);

            // Observe a short-lived IDSService (clears fallbackSvc1), then release it so weak ref becomes nil!
            @autoreleasepool {
                MockIDSService *ephemeralObserved = [[MockIDSService alloc] init];
                ephemeralObserved.canSend = NO;
                ephemeralObserved.devices = @[];
                ephemeralObserved.accounts = [NSSet set];
                unixnu_airdrop_compat_observe_ids_service_for_testing(ephemeralObserved,
                                                                      @"com.apple.private.alloy.nearby");
                unixnu_airdrop_compat_refresh_ids_sync_for_testing();
                assert(unixnu_airdrop_compat_is_active_for_testing() == 1);
            }
            // Weak observedNearbyIdsService is now nil; next refresh MUST recreate fallback (call 3 -> fallbackSvc2)!
            g_fallbackSvc2.canSend = YES;
            unixnu_airdrop_compat_refresh_ids_sync_for_testing();
            assert(g_fallbackFactoryCalls == 3);
            assert(unixnu_airdrop_compat_is_active_for_testing() == 0);

            // An Unavailable service must NOT overwrite known Registered state back to Unregistered!
            @autoreleasepool {
                id unreadable = [[NSObject alloc] init];
                unixnu_airdrop_compat_observe_ids_service_for_testing(unreadable, @"com.apple.private.alloy.nearby");
                unixnu_airdrop_compat_refresh_ids_sync_for_testing();
                assert(unixnu_airdrop_compat_is_active_for_testing() == 0);
            }

            // 12f. Live preference kill-switch must stop background IDSService fallback creation & probing.
            const char *prefDom = getenv("UNIXNU_AIRDROP_COMPAT_PREF_DOMAIN");
            assert(prefDom != nullptr && prefDom[0] != '\0');
            CFStringRef domRef = CFStringCreateWithCString(kCFAllocatorDefault, prefDom, kCFStringEncodingUTF8);
            CFPreferencesSetAppValue(CFSTR("UnixnuAirdropCompatDisabled"), kCFBooleanTrue, domRef);
            CFPreferencesAppSynchronize(domRef);
            int callsBeforeOff = g_fallbackFactoryCalls;
            {
                @autoreleasepool {
                    MockIDSService *tmpObs = [[MockIDSService alloc] init];
                    tmpObs.canSend = NO;
                    unixnu_airdrop_compat_observe_ids_service_for_testing(tmpObs, @"com.apple.private.alloy.nearby");
                }
            }
            unixnu_airdrop_compat_refresh_ids_sync_for_testing();
            assert(g_fallbackFactoryCalls == callsBeforeOff);
            CFPreferencesSetAppValue(CFSTR("UnixnuAirdropCompatDisabled"), nullptr, domRef);
            CFPreferencesAppSynchronize(domRef);
            CFRelease(domRef);
            // Once re-enabled, background probing resumes cleanly.
            unixnu_airdrop_compat_refresh_ids_sync_for_testing();
            assert(g_fallbackFactoryCalls > callsBeforeOff);

            unixnu_airdrop_compat_set_ids_fallback_factory_for_testing(nullptr);
            unixnu_airdrop_compat_set_nearby_ids_registered_for_testing(0);
            g_fallbackSvc1 = nil;
            g_fallbackSvc2 = nil;
            g_fallbackUnavailableObj = nil;
        }

        // 13. Transient read errors, unsafe permissions, FIFO DoS, symlink parent & read-only dir (OPEN-3 / D3 / D6 / D7)
        {
            const char *keyPath = getenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH");
            assert(keyPath != nullptr && keyPath[0] != '\0');
            NSData *origKeyPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(origKeyPK != nil && origKeyPK.length == 32);

            // 13a. Transient EACCES (0000): must NOT overwrite existing key file on disk! (Skip if running as root.)
            if (geteuid() != 0) {
                assert(chmod(keyPath, 0000) == 0);
                unixnu_airdrop_compat_reset_local_identity_for_testing();
                NSData *ephemeralPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
                assert(ephemeralPK != nil && ephemeralPK.length == 32 && ![ephemeralPK isEqualToData:origKeyPK]);
                struct stat stEacces;
                assert(stat(keyPath, &stEacces) == 0 && (stEacces.st_mode & 0777) == 0000);
                assert(chmod(keyPath, 0600) == 0);
                unixnu_airdrop_compat_reset_local_identity_for_testing();
                NSData *restoredPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
                assert([restoredPK isEqualToData:origKeyPK]);
            }

            // 13b. Unsafe permissions (0644): must refuse to trust or overwrite exposed key file!
            assert(chmod(keyPath, 0644) == 0);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *unsafeFallbackPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(unsafeFallbackPK != nil && unsafeFallbackPK.length == 32 && ![unsafeFallbackPK isEqualToData:origKeyPK]);
            struct stat stUnsafe;
            assert(stat(keyPath, &stUnsafe) == 0 && (stUnsafe.st_mode & 0777) == 0644);
            assert(chmod(keyPath, 0600) == 0);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *reloadedAfterFixMode = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert([reloadedAfterFixMode isEqualToData:origKeyPK]);

            std::string savedPath(keyPath);
            NSString *baseDir = [[NSString stringWithUTF8String:keyPath] stringByDeletingLastPathComponent];

            // 13c. FIFO at keyPath must NOT hang open() and must NOT overwrite FIFO (OPEN-3).
            NSString *fifoPath = [baseDir stringByAppendingPathComponent:@"fifo-key.bin"];
            assert(mkfifo(fifoPath.fileSystemRepresentation, 0600) == 0);
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", fifoPath.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *fifoFallbackPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(fifoFallbackPK != nil && fifoFallbackPK.length == 32);
            struct stat stFifo;
            assert(lstat(fifoPath.fileSystemRepresentation, &stFifo) == 0 && S_ISFIFO(stFifo.st_mode));
            (void)unlink(fifoPath.fileSystemRepresentation);

            // 13d. Symlinked parent directory must be refused on BOTH write AND read of an existing 0600 file (OPEN-3a).
            NSString *realSub = [baseDir stringByAppendingPathComponent:@"real-sub"];
            NSString *linkSub = [baseDir stringByAppendingPathComponent:@"link-sub"];
            assert(mkdir(realSub.fileSystemRepresentation, 0700) == 0);
            assert(symlink(realSub.fileSystemRepresentation, linkSub.fileSystemRepresentation) == 0);
            NSString *linkKeyPath = [linkSub stringByAppendingPathComponent:@"ed25519-key.bin"];
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", linkKeyPath.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *linkFallbackPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(linkFallbackPK != nil && linkFallbackPK.length == 32);
            NSString *realTargetFile = [realSub stringByAppendingPathComponent:@"ed25519-key.bin"];
            struct stat stLinkTarget;
            assert(lstat(realTargetFile.fileSystemRepresentation, &stLinkTarget) != 0);
            // Persist a real key inside realSub, then confirm reading through linkSub STILL refuses it!
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", realTargetFile.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *realSubPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(realSubPK != nil && realSubPK.length == 32);
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", linkKeyPath.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *readViaSymlinkParentPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(readViaSymlinkParentPK != nil && readViaSymlinkParentPK.length == 32 &&
                   ![readViaSymlinkParentPK isEqualToData:realSubPK]);

            // 13d-file. Direct file symlink at keyPath must be refused on BOTH read and write (OPEN-3a).
            NSString *directSymlinkPath = [baseDir stringByAppendingPathComponent:@"direct-link-key.bin"];
            assert(symlink(realTargetFile.fileSystemRepresentation, directSymlinkPath.fileSystemRepresentation) == 0);
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", directSymlinkPath.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *directLinkPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(directLinkPK != nil && directLinkPK.length == 32 && ![directLinkPK isEqualToData:realSubPK]);
            struct stat stDirectLink;
            assert(lstat(directSymlinkPath.fileSystemRepresentation, &stDirectLink) == 0 && S_ISLNK(stDirectLink.st_mode));
            // Confirm realTargetFile was NOT overwritten through the symlink.
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", realTargetFile.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *realSubStillIntact = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert([realSubStillIntact isEqualToData:realSubPK]);

            // 13d-extra. Pre-existing unrelated 0755 parent dir must NOT be fchmod'd to 0700 (OPEN-3b).
            NSString *sharedDir = [baseDir stringByAppendingPathComponent:@"preexisting-0755"];
            assert(mkdir(sharedDir.fileSystemRepresentation, 0755) == 0);
            assert(chmod(sharedDir.fileSystemRepresentation, 0755) == 0);
            NSString *sharedKeyPath = [sharedDir stringByAppendingPathComponent:@"ed25519-key.bin"];
            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", sharedKeyPath.fileSystemRepresentation, 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
            NSData *sharedDirPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            assert(sharedDirPK != nil && sharedDirPK.length == 32);
            struct stat stShared;
            assert(stat(sharedDir.fileSystemRepresentation, &stShared) == 0 && (stShared.st_mode & 0777) == 0755);

            // 13e. Read-only (0500) parent directory exercises persistLocalKeyFile failure with zero leftover .tmp.* (D7).
            if (geteuid() != 0) {
                NSString *roDir = [baseDir stringByAppendingPathComponent:@"ro-dir"];
                assert(mkdir(roDir.fileSystemRepresentation, 0700) == 0);
                assert(chmod(roDir.fileSystemRepresentation, 0500) == 0);
                NSString *roKeyPath = [roDir stringByAppendingPathComponent:@"ed25519-key.bin"];
                setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", roKeyPath.fileSystemRepresentation, 1);
                unixnu_airdrop_compat_reset_local_identity_for_testing();
                NSData *roFallbackPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
                assert(roFallbackPK != nil && roFallbackPK.length == 32);
                DIR *d = opendir(roDir.fileSystemRepresentation);
                assert(d != nullptr);
                int entries = 0;
                for (struct dirent *de = readdir(d); de != nullptr; de = readdir(d)) {
                    if (strcmp(de->d_name, ".") != 0 && strcmp(de->d_name, "..") != 0) {
                        ++entries;
                    }
                }
                closedir(d);
                assert(entries == 0);
                assert(chmod(roDir.fileSystemRepresentation, 0700) == 0);
            }

            setenv("UNIXNU_AIRDROP_COMPAT_KEY_PATH", savedPath.c_str(), 1);
            unixnu_airdrop_compat_reset_local_identity_for_testing();
        }

        // 13f. Mode 2 sign failure after reading edSKData must NOT increment g_serverLocalSignCount (D2).
        {
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
            Class cuSessCls = objc_getClass("CUPairingSession");
            id srv = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(srv, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setLabel:"),
                                                  @"RPPairingDistributedActor-MODE2FAIL");
            ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    (void)d;
                    // Read edSKData on Self (sets LocalSubstituted), then fail returning nil!
                    (void)((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edSKData"));
                    if (outErr) {
                        *outErr = [NSError errorWithDomain:NSOSStatusErrorDomain code:-6743 userInfo:nil];
                    }
                    return nil;
                });
            ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("activate"));
            id wrappedS = ((id (*)(id, SEL))objc_msgSend)(srv, sel_registerName("signDataHandler"));
            NSError *err = nil;
            NSData *sig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(
                4u, [@"mode2-fail" dataUsingEncoding:NSUTF8StringEncoding], &err);
            assert(sig == nil && err != nil && err.code == -6743);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore);
            ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("invalidate"));
        }

        // 13g. Public-only / keyless Self (type 1) inside RPPairing* signDataHandler must NEVER leak localSk,
        //      fabricate localPk, or forge signatures (OPEN-1 regression).
        {
            NSData *selfOrigPK = [((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edPKData")) copy];
            id pubOnlySelf = makeRpVerifyOnly(1, selfOrigPK);
            Class rpIdCls = objc_getClass("RPIdentity");
            id keylessSelf = ((id (*)(id, SEL, int))objc_msgSend)([rpIdCls alloc], sel_registerName("initWithType:"), 1);
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
            Class cuSessCls = objc_getClass("CUPairingSession");
            id srv = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(srv, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setLabel:"),
                                                  @"RPPairingDistributedActor-PUBONLY");
            ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    // Keyless Self must keep edPKData == nil and edSKData == nil.
                    assert(((id (*)(id, SEL))objc_msgSend)(keylessSelf, sel_registerName("edPKData")) == nil);
                    assert(((id (*)(id, SEL))objc_msgSend)(keylessSelf, sel_registerName("edSKData")) == nil);
                    // Public-only Self must keep original edPKData (NEVER substitute localPk without SK),
                    // keep edSKData == nil, and must NOT forge signatures!
                    NSData *pubOnlyPk = ((NSData *(*)(id, SEL))objc_msgSend)(pubOnlySelf, sel_registerName("edPKData"));
                    assert(pubOnlyPk != nil && [pubOnlyPk isEqualToData:selfOrigPK]);
                    assert(((id (*)(id, SEL))objc_msgSend)(pubOnlySelf, sel_registerName("edSKData")) == nil);
                    NSError *e1 = nil;
                    NSData *forged = ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                        pubOnlySelf, sel_registerName("signData:error:"), d, &e1);
                    assert(forged == nil);
                    uint8_t sigBuf[64] = {};
                    NSError *e2 = nil;
                    BOOL ptrForged = ((BOOL (*)(id, SEL, const void *, size_t, uint8_t[64], NSError **))objc_msgSend)(
                        pubOnlySelf, sel_registerName("signDataPtr:dataLen:signatureBytes:error:"),
                        d.bytes, d.length, sigBuf, &e2);
                    assert(ptrForged == NO);
                    // Scanning [pubOnlySelf, tabletTempSelf] must select tabletTempSelf rather than hijacking!
                    for (id cand in @[pubOnlySelf, tabletTempSelf]) {
                        id sk = ((id (*)(id, SEL))objc_msgSend)(cand, sel_registerName("edSKData"));
                        if (sk) {
                            return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                                cand, sel_registerName("signData:error:"), d, outErr);
                        }
                    }
                    return nil;
                });
            ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("activate"));
            id wrappedS = ((id (*)(id, SEL))objc_msgSend)(srv, sel_registerName("signDataHandler"));
            NSData *msg = [@"pubonly-check" dataUsingEncoding:NSUTF8StringEncoding];
            NSError *err = nil;
            NSData *sig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(4u, msg, &err);
            assert(sig != nil && sig.length == 64 && err == nil);
            BOOL tempOk = ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                tabletTempSelf, sel_registerName("verifySignature:data:error:"), sig, msg, &err);
            assert(tempOk == YES);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore);
            ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("invalidate"));

            // 13g-pair. Pairing [pubOnlySelf edPKData] with cached origSelfSK via CUPairingIdentity must NOT
            //           corrupt the Ed25519 (pk, sk) pair; Mode 3 must cleanly substitute localIdentity (R4 OPEN-1).
            NSData *selfOrigSK = [((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edSKData")) copy];
            Class cuIdCls = objc_getClass("CUPairingIdentity");
            id srvPair = [[cuSessCls alloc] init];
            ((void (*)(id, SEL, unsigned int))objc_msgSend)(srvPair, sel_registerName("setSessionType:"), 4u);
            ((void (*)(id, SEL, id))objc_msgSend)(srvPair, sel_registerName("setLabel:"),
                                                  @"RPPairingDistributedActor-PUBONLY-PAIR");
            ((void (*)(id, SEL, id))objc_msgSend)(srvPair, sel_registerName("setSignDataHandler:"),
                ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                    (void)f;
                    NSData *pk = ((NSData *(*)(id, SEL))objc_msgSend)(pubOnlySelf, sel_registerName("edPKData"));
                    assert(pk != nil && [pk isEqualToData:selfOrigPK]);
                    id tmp = [[cuIdCls alloc] init];
                    ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"), pk);
                    ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"), selfOrigSK);
                    return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                        tmp, sel_registerName("signData:error:"), d, outErr);
                });
            ((void (*)(id, SEL))objc_msgSend)(srvPair, sel_registerName("activate"));
            id wrappedPair = ((id (*)(id, SEL))objc_msgSend)(srvPair, sel_registerName("signDataHandler"));
            NSData *pairMsg = [@"pubonly-pair-mode3" dataUsingEncoding:NSUTF8StringEncoding];
            NSError *pairErr = nil;
            NSData *pairSig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedPair)(4u, pairMsg, &pairErr);
            assert(pairSig != nil && pairSig.length == 64 && pairErr == nil);
            NSData *curLocalPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
            id localVerify = makeRpVerifyOnly(13, curLocalPK);
            assert(((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                       localVerify, sel_registerName("verifySignature:data:error:"), pairSig, pairMsg, &pairErr) == YES);
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore + 1);
            ((void (*)(id, SEL))objc_msgSend)(srvPair, sel_registerName("invalidate"));
        }

        // 13h. Probing keyless OR keyed non-Self / TemporarySelf identities inside RPPairing* signDataHandler
        //      must NOT poison Mode-3 cached raw Self substitution or Mode-2 multi-candidate scans (R3/R4 OPEN-1/2).
        {
            NSData *selfOrigPK = [((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edPKData")) copy];
            NSData *selfOrigSK = [((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edSKData")) copy];
            NSData *tempOrigPK = [((NSData *(*)(id, SEL))objc_msgSend)(tabletTempSelf, sel_registerName("edPKData")) copy];
            id peerNoKey = makeRpVerifyOnly(2, selfOrigPK);       // SameAccountDevice, edSKData == nil
            id tempNoKey = makeRpVerifyOnly(14, tempOrigPK);      // TemporarySelf, edSKData == nil
            id keyedCommunal = makeRpIdentity(16);                // CommunalSelf, edSKData != nil
            Class cuSessCls = objc_getClass("CUPairingSession");
            Class cuIdCls = objc_getClass("CUPairingIdentity");
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
            uint32_t tempBefore = unixnu_airdrop_compat_temp_self_passthrough_count_for_testing();
            for (int probeCase = 0; probeCase < 4; ++probeCase) {
                id srv = [[cuSessCls alloc] init];
                ((void (*)(id, SEL, unsigned int))objc_msgSend)(srv, sel_registerName("setSessionType:"), 4u);
                ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setLabel:"),
                                                      @"RPPairingDistributedActor-PROBE");
                ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setSignDataHandler:"),
                    ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                        (void)f;
                        if (probeCase < 2) {
                            id probeIdent = (probeCase == 0) ? peerNoKey : tempNoKey;
                            // Probe keyless candidate via edSKData, signData:error:, and signDataPtr:...:
                            assert(((id (*)(id, SEL))objc_msgSend)(probeIdent, sel_registerName("edSKData")) == nil);
                            NSError *e1 = nil;
                            assert(((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                                       probeIdent, sel_registerName("signData:error:"), d, &e1) == nil);
                            uint8_t sigBuf[64] = {};
                            NSError *e2 = nil;
                            assert(((BOOL (*)(id, SEL, const void *, size_t, uint8_t[64], NSError **))objc_msgSend)(
                                       probeIdent, sel_registerName("signDataPtr:dataLen:signatureBytes:error:"),
                                       d.bytes, d.length, sigBuf, &e2) == NO);
                        } else {
                            // Probe KEYED TemporarySelf (case 2) or KEYED CommunalSelf (case 3) via edSKData getter:
                            id keyedProbe = (probeCase == 2) ? tabletTempSelf : keyedCommunal;
                            NSData *probeSk = ((NSData *(*)(id, SEL))objc_msgSend)(keyedProbe, sel_registerName("edSKData"));
                            assert(probeSk != nil && probeSk.length == 32);
                        }
                        // Then fall back to Mode 3 cached raw Self bytes.
                        id tmp = [[cuIdCls alloc] init];
                        ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"), selfOrigPK);
                        ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"), selfOrigSK);
                        return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                            tmp, sel_registerName("signData:error:"), d, outErr);
                    });
                ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("activate"));
                id wrappedS = ((id (*)(id, SEL))objc_msgSend)(srv, sel_registerName("signDataHandler"));
                NSData *msg = [@"probe-mode3-fallback" dataUsingEncoding:NSUTF8StringEncoding];
                NSError *err = nil;
                NSData *sig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(4u, msg, &err);
                assert(sig != nil && sig.length == 64 && err == nil);
                NSData *curLocalPK = unixnu_airdrop_compat_copy_local_public_key_for_testing();
                id localVerify = makeRpVerifyOnly(13, curLocalPK);
                assert(((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                           localVerify, sel_registerName("verifySignature:data:error:"), sig, msg, &err) == YES);
                ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("invalidate"));
            }
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore + 4);
            assert(unixnu_airdrop_compat_temp_self_passthrough_count_for_testing() == tempBefore);

            // Multi-candidate edSKData scan in BOTH orders: classification must match actual signing key!
            for (int useTemp = 0; useTemp < 2; ++useTemp) {
                uint32_t s0 = unixnu_airdrop_compat_server_sign_count_for_testing();
                uint32_t t0 = unixnu_airdrop_compat_temp_self_passthrough_count_for_testing();
                id srv = [[cuSessCls alloc] init];
                ((void (*)(id, SEL, unsigned int))objc_msgSend)(srv, sel_registerName("setSessionType:"), 4u);
                ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setLabel:"),
                                                      @"RPPairingDistributedActor-MULTISCAN");
                ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setSignDataHandler:"),
                    ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                        (void)f;
                        // Read BOTH edPKData/edSKData in order [Self, TempSelf] (useTemp=0) or [TempSelf, Self] (useTemp=1)
                        NSData *selfPk = ((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edPKData"));
                        NSData *selfSk = ((NSData *(*)(id, SEL))objc_msgSend)(tabletSelf, sel_registerName("edSKData"));
                        NSData *tempPk = ((NSData *(*)(id, SEL))objc_msgSend)(tabletTempSelf, sel_registerName("edPKData"));
                        NSData *tempSk = ((NSData *(*)(id, SEL))objc_msgSend)(tabletTempSelf, sel_registerName("edSKData"));
                        id tmp = [[cuIdCls alloc] init];
                        ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"),
                                                              useTemp ? tempPk : selfPk);
                        ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"),
                                                              useTemp ? tempSk : selfSk);
                        return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                            tmp, sel_registerName("signData:error:"), d, outErr);
                    });
                ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("activate"));
                id wrappedS = ((id (*)(id, SEL))objc_msgSend)(srv, sel_registerName("signDataHandler"));
                NSData *msg = [@"multi-scan-classify" dataUsingEncoding:NSUTF8StringEncoding];
                NSError *err = nil;
                NSData *sig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(4u, msg, &err);
                assert(sig != nil && sig.length == 64 && err == nil);
                if (useTemp == 0) {
                    assert(unixnu_airdrop_compat_server_sign_count_for_testing() == s0 + 1);
                    assert(unixnu_airdrop_compat_temp_self_passthrough_count_for_testing() == t0);
                } else {
                    assert(unixnu_airdrop_compat_server_sign_count_for_testing() == s0);
                    assert(unixnu_airdrop_compat_temp_self_passthrough_count_for_testing() == t0 + 1);
                }
                ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("invalidate"));
            }
        }

        // 14. TemporarySelf ring eviction & unobserved key fail-safe in rawCached mode (D4 regression)
        {
            id temp0 = makeRpIdentity(14);
            NSData *temp0PK = [((NSData *(*)(id, SEL))objc_msgSend)(temp0, sel_registerName("edPKData")) copy];
            NSData *temp0SK = [((NSData *(*)(id, SEL))objc_msgSend)(temp0, sel_registerName("edSKData")) copy];
            // Observe 20 distinct TemporarySelf keys to completely evict temp0 from the 16-slot TempSelf cache.
            for (int i = 0; i < 20; ++i) {
                id extra = makeRpIdentity(14);
                (void)((NSData *(*)(id, SEL))objc_msgSend)(extra, sel_registerName("edPKData"));
            }

            // Also generate an unobserved raw keypair (never passed through RPIdentity).
            Class cuIdCls = objc_getClass("CUPairingIdentity");
            id unobsCu = [[cuIdCls alloc] init];
            ((void (*)(id, SEL))objc_msgSend)(unobsCu, sel_registerName("setRandomKeyPair"));
            NSData *unobsPK = [((NSData *(*)(id, SEL))objc_msgSend)(unobsCu, sel_registerName("publicKey")) copy];
            NSData *unobsSK = [((NSData *(*)(id, SEL))objc_msgSend)(unobsCu, sel_registerName("secretKey")) copy];
            id unobsVerify = makeRpVerifyOnly(14, unobsPK);

            Class cuSessCls = objc_getClass("CUPairingSession");
            uint32_t srvBefore = unixnu_airdrop_compat_server_sign_count_for_testing();
            for (int k = 0; k < 2; ++k) {
                NSData *usePK = (k == 0) ? temp0PK : unobsPK;
                NSData *useSK = (k == 0) ? temp0SK : unobsSK;
                id verifyId = (k == 0) ? temp0 : unobsVerify;
                id srv = [[cuSessCls alloc] init];
                ((void (*)(id, SEL, unsigned int))objc_msgSend)(srv, sel_registerName("setSessionType:"), 4u);
                ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setLabel:"),
                                                      @"RPPairingDistributedActor-EVICT");
                ((void (*)(id, SEL, id))objc_msgSend)(srv, sel_registerName("setSignDataHandler:"),
                    ^NSData *(uint32_t f, NSData *d, NSError **outErr) {
                        (void)f;
                        id tmp = [[cuIdCls alloc] init];
                        ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setPublicKey:"), usePK);
                        ((void (*)(id, SEL, id))objc_msgSend)(tmp, sel_registerName("setSecretKey:"), useSK);
                        return ((NSData *(*)(id, SEL, id, NSError **))objc_msgSend)(
                            tmp, sel_registerName("signData:error:"), d, outErr);
                    });
                ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("activate"));
                id wrappedS = ((id (*)(id, SEL))objc_msgSend)(srv, sel_registerName("signDataHandler"));
                NSData *msg = [@"evict-and-unobserved-check" dataUsingEncoding:NSUTF8StringEncoding];
                NSError *serr = nil;
                NSData *sig = ((NSData * (^)(uint32_t, NSData *, NSError **))wrappedS)(0, msg, &serr);
                assert(sig != nil && sig.length == 64 && serr == nil);
                BOOL ok = ((BOOL (*)(id, SEL, id, id, NSError **))objc_msgSend)(
                    verifyId, sel_registerName("verifySignature:data:error:"), sig, msg, &serr);
                assert(ok == YES);
                ((void (*)(id, SEL))objc_msgSend)(srv, sel_registerName("invalidate"));
            }
            assert(unixnu_airdrop_compat_server_sign_count_for_testing() == srvBefore);
        }

        printf("PASS: airdrop-compat suppressed=%u server_local=%u temp_self_pass=%u scoped=%u rpclient_sub=%u\n",
               unixnu_airdrop_compat_suppressed_count_for_testing(),
               unixnu_airdrop_compat_server_sign_count_for_testing(),
               unixnu_airdrop_compat_temp_self_passthrough_count_for_testing(),
               unixnu_airdrop_compat_scoped_sessions_count_for_testing(),
               unixnu_airdrop_compat_rpclient_self_substituted_count_for_testing());
    }
    return 0;
}
"""


def _check_unified_diff_hunks(text: str) -> None:
    lines = text.splitlines()
    i = 0
    hunks = 0
    while i < len(lines):
        m = re.match(r"^@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@", lines[i])
        if not m:
            i += 1
            continue
        hunks += 1
        old_expected = int(m.group(1)) if m.group(1) is not None else 1
        new_expected = int(m.group(2)) if m.group(2) is not None else 1
        old_count = 0
        new_count = 0
        i += 1
        while i < len(lines) and not lines[i].startswith(("@@ ", "diff --git ", "--- ", "+++ ")):
            ln = lines[i]
            if ln.startswith("+"):
                new_count += 1
            elif ln.startswith("-"):
                old_count += 1
            elif ln.startswith(" "):
                old_count += 1
                new_count += 1
            elif ln.startswith("\\"):
                pass
            else:
                break
            i += 1
        if (old_count, new_count) != (old_expected, new_expected):
            raise AssertionError(
                f"hunk #{hunks} line count mismatch: header=({old_expected},{new_expected}) "
                f"actual=({old_count},{new_count})"
            )
    if hunks < 3:
        raise AssertionError(f"expected at least 3 diff hunks, saw {hunks}")


class AirdropCompatTests(unittest.TestCase):
    def test_source_invariants_and_optional_kernel_patch(self) -> None:
        if PATCH.is_file():
            text = PATCH.read_text(encoding="utf-8")
            _check_unified_diff_hunks(text)
            for marker in (
                '"music-bridge"',
                '"ids-compat"',
                '"airdrop-compat"',
                '"/usr/libexec/rapportd"',
                '"DYLD_INSERT_LIBRARIES=/usr/lib/libunixnu_airdrop_compat.dylib"',
                '"com.apple.rapportd"',
                "compat_enabled[3]",
                "amfi_enabled[3]",
                'kAirdropArg[] __attribute__((section("__DATA_CONST,__const")))',
                'kAirdropPath[] __attribute__((section("__DATA_CONST,__const")))',
                'kAirdropInsert[] __attribute__((section("__DATA_CONST,__const")))',
                'kAirdropId[] __attribute__((section("__DATA_CONST,__const")))',
                "csblob_get_platform_binary(blob)",
            ):
                self.assertIn(marker, text)

            bbr = BUILD_BOOT_RUNTIME.read_text(encoding="utf-8")
            for marker in (
                "airdrop_report = None",
                "script('airdrop-compat/build.py', airdrop, 'macos27', '--pagesize', str(pagesize))",
                "'airdrop-compat-addon.bin'",
                "airdrop-compat.json",
                "or airdrop_report is not None",
            ):
                self.assertIn(marker, bbr)

        # Sandbox, scoping, locking & +load safety invariants in AirdropCompat.mm
        src = (AIRDROP_COMPAT_DIR / "AirdropCompat.mm").read_text(encoding="utf-8")
        for marker in (
            'kDefaultPrefDomain[] = "com.apple.rapport"',
            'kDisablePrefKey[] = "UnixnuAirdropCompatDisabled"',
            'kLocalKeyDirName[] = "org.unixnu.airdrop-compat"',
            "initWithService:serviceDomain:",
            "ScopedIdsInitDepth",
            "getIdentitiesWithFlags:completion:",
            "getIdentitiesWithCompletion:",
            "ScopedRpClientGetDepth",
            "shouldScopeRpClientQuery",
            "com.apple.rapport.pairingdaemon",
            "cloneRpIdentity",
            "installMethodPatchTable",
            "evaluateIdsService",
            "signatureMatchesObservedSelf",
            "PTHREAD_MUTEX_INITIALIZER",
        ):
            self.assertIn(marker, src)
        self.assertNotIn("g_probeScheduled", src)

    def test_arm64e_packaging_4k_signature_and_no_inits(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "staged"
            clean_env = dict(os.environ)
            clean_env.pop("UNIXNU_PAGE_SIZE", None)
            subprocess.run(
                [sys.executable, str(AIRDROP_COMPAT_DIR / "build.py"), str(out), "macos27"],
                env=clean_env,
                check=True,
            )
            report = json.loads((out / "report.json").read_text(encoding="utf-8"))
            self.assertTrue(report["built"])
            self.assertRegex(report["cdhash"], r"^[0-9a-f]{40}$")
            dylib = out / "lib/libunixnu_airdrop_compat.dylib"
            self.assertTrue(dylib.is_file())
            self.assertIn("lib/libunixnu_airdrop_compat.dylib", report["files"])

            lipo = subprocess.check_output(["lipo", "-archs", str(dylib)], text=True).strip()
            self.assertEqual(lipo, "arm64e")
            otool = subprocess.check_output(["otool", "-l", str(dylib)], text=True)
            self.assertNotIn("__mod_init_func", otool)
            self.assertIn("/usr/lib/libunixnu_airdrop_compat.dylib", otool)
            exported = subprocess.check_output(["nm", "-gU", str(dylib)], text=True)
            self.assertNotIn("_for_testing", exported)
            cs = subprocess.run(
                ["codesign", "--display", "--verbose=4", str(dylib)],
                check=True,
                capture_output=True,
                text=True,
            ).stderr
            self.assertIn("Page size=4096", cs)
            self.assertIn("Identifier=org.unixnu.airdrop-compat", cs)
            # Explicit --pagesize must work even when UNIXNU_PAGE_SIZE is empty or malformed.
            bad_env = dict(os.environ, UNIXNU_PAGE_SIZE="not-a-number")
            out16 = Path(td) / "out16"
            subprocess.run(
                [sys.executable, str(AIRDROP_COMPAT_DIR / "build.py"), str(out16), "macos27", "--pagesize", "16384"],
                env=bad_env,
                check=True,
            )
            report16 = json.loads((out16 / "report.json").read_text(encoding="utf-8"))
            self.assertEqual(report16["page_size"], 16384)
            cs16 = subprocess.run(
                ["codesign", "--display", "--verbose=4", str(out16 / "lib/libunixnu_airdrop_compat.dylib")],
                check=True,
                capture_output=True,
                text=True,
            ).stderr
            self.assertIn("Page size=16384", cs16)

    def test_rapport_pairing_asan_ubsan(self) -> None:
        sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
        pref_domain = f"org.unixnu.airdrop-compat.test.{os.getpid()}"
        pref_plist = Path.home() / "Library/Preferences" / f"{pref_domain}.plist"
        try:
            with tempfile.TemporaryDirectory() as td:
                base = Path(td)
                src = base / "harness.mm"
                exe = base / "harness"
                src.write_text(HARNESS_MM, encoding="utf-8")
                subprocess.run(
                    [
                        "xcrun",
                        "--sdk",
                        "macosx",
                        "clang++",
                        "-std=c++17",
                        "-isysroot",
                        sdk,
                        "-O1",
                        "-g",
                        "-fsanitize=address,undefined",
                        "-fno-sanitize-recover=all",
                        "-fobjc-arc",
                        "-DUNIXNU_AIRDROP_COMPAT_TESTING=1",
                        "-Wall",
                        "-Wextra",
                        "-Werror",
                        "-framework",
                        "Foundation",
                        "-framework",
                        "CoreFoundation",
                        "-framework",
                        "Security",
                        str(AIRDROP_COMPAT_DIR / "AirdropCompat.mm"),
                        str(src),
                        "-o",
                        str(exe),
                    ],
                    check=True,
                )

                # 1. Non-rapportd process isolation & DYLD_INSERT_LIBRARIES cleanup
                compat_env_keys = (
                    "UNIXNU_AIRDROP_COMPAT_DISABLE",
                    "UNIXNU_AIRDROP_COMPAT_FORCE",
                    "UNIXNU_AIRDROP_COMPAT_FORCE_ACTIVE",
                    "UNIXNU_AIRDROP_COMPAT_KEEP_ENV",
                    "UNIXNU_AIRDROP_COMPAT_KEY_PATH",
                    "UNIXNU_AIRDROP_COMPAT_PREF_DOMAIN",
                )
                env_non_rapport = dict(os.environ)
                for k in compat_env_keys:
                    env_non_rapport.pop(k, None)
                env_non_rapport["DYLD_INSERT_LIBRARIES"] = "/usr/lib/libz.1.dylib"
                res_iso = subprocess.run([str(exe), "non_rapportd"], env=env_non_rapport, capture_output=True, text=True, timeout=30.0)
                self.assertEqual(
                    res_iso.returncode,
                    0,
                    f"non_rapportd rc={res_iso.returncode}\nstdout:\n{res_iso.stdout}\nstderr:\n{res_iso.stderr}",
                )
                self.assertIn("PASS: non_rapportd_isolated", res_iso.stdout)

                # 2. Kill-switch env var UNIXNU_AIRDROP_COMPAT_DISABLE=1
                env_dis = dict(os.environ)
                for k in compat_env_keys:
                    env_dis.pop(k, None)
                env_dis["UNIXNU_AIRDROP_COMPAT_DISABLE"] = "1"
                env_dis["UNIXNU_AIRDROP_COMPAT_FORCE"] = "1"
                res_dis = subprocess.run([str(exe), "env_disabled"], env=env_dis, capture_output=True, text=True, timeout=30.0)
                self.assertEqual(
                    res_dis.returncode,
                    0,
                    f"env_disabled rc={res_dis.returncode}\nstdout:\n{res_dis.stdout}\nstderr:\n{res_dis.stderr}",
                )
                self.assertIn("PASS: env_disabled", res_dis.stdout)

                # 3. Full functional + concurrency + persistence + kill-switch ASan/UBSan suite
                env_full = dict(os.environ)
                for k in compat_env_keys:
                    env_full.pop(k, None)
                env_full["UNIXNU_AIRDROP_COMPAT_KEY_PATH"] = str(base / "keys/ed25519-key.bin")
                env_full["UNIXNU_AIRDROP_COMPAT_PREF_DOMAIN"] = pref_domain
                res_full = subprocess.run([str(exe), "full"], env=env_full, capture_output=True, text=True, timeout=30.0)
                self.assertEqual(
                    res_full.returncode,
                    0,
                    f"full rc={res_full.returncode}\nstdout:\n{res_full.stdout}\nstderr:\n{res_full.stderr}",
                )
                self.assertIn("PASS: airdrop-compat", res_full.stdout)
        finally:
            if pref_plist.exists():
                pref_plist.unlink()


if __name__ == "__main__":
    unittest.main()
