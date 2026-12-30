# AirDrop pairing compatibility for macOS (`libunixnu_airdrop_compat.dylib`)

Copyright (c) 2026, UniXNU contributors. All rights reserved.
SPDX-License-Identifier: BSD-2-Clause-Patent

Ported from [UniXNU/UniXNU #381](https://github.com/UniXNU/UniXNU/pull/381)
(snapshot `45d3308c932cc32ee3b604900ed4e347a4ba59d1`) to `GuangYiDing/UniXNU`
(`opd2515` branch) so board repositories consume the shared component directly
via `scripts/airdrop-compat/build.py` instead of vendoring duplicate sources.

## Scope & Hardening

`libunixnu_airdrop_compat.dylib` targets `/usr/libexec/rapportd` on macOS 27
boards without Apple SEP/BAA hardware when `com.apple.private.alloy.nearby`
IDS registration is unavailable:

- **PairVerify scoping**: Only `CUPairingSession` instances with label prefix
  `RPPairing` and `sessionType` 3 (PairVerifyClient) or 4 (PairVerifyServer)
  are wrapped. `CLinkCnx-*` (CompanionLink / AirPlay / HomePod), `PairSetup`
  (`sessionType` 1/2), non-`rapportd` processes, and IDS-registered systems
  stay untouched.
- **Strict `RPClient` query allowlist & immutability**: `RPClient` identity
  rewriting applies strictly to RPPairing dispatch queues
  (`com.apple.rapport.pairingdaemon`, `com.apple.rapport.RPPairing*`,
  `com.apple.rapport.PairingReceiverController`) requesting `Self`, and clones
  each substituted `RPIdentity` via `NSSecureCoding` instead of mutating
  caller objects in-place. Other in-process callers (such as
  `com.apple.rapport.identitySyncService.RPClient`,
  `com.apple.rapport.RPDaemonQueue`, and default-queue callers) are untouched.
- **Atomic hook installation**: Required Objective-C selectors are validated
  before patching any IMP; any installation failure rolls back all patches and
  leaves `isAirdropCompatActive()` false.
- **Non-stale IDS refresh**: `evaluateIdsService` distinguishes
  `Registered`, `Unregistered`, and `Unavailable`. Fallback `IDSService`
  creation is retried if an initial probe fails or an observed weak `IDSService`
  instance is released.
- **Safe local key persistence**: File I/O and key generation serialize on a
  `pthread_mutex_t` outside `os_unfair_lock`, validate regular file ownership
  and `0600` permissions, and never overwrite an existing key file on transient
  read errors (`EACCES`/`EIO`/`EMFILE`) or unsafe permissions/ownership.
- **Positive `Self` matching for raw-cached signing**: In cached raw-key
  fallback mode, signatures are substituted only when they positively verify
  against an observed iCloud `Self` (type 1) public key, preserving evicted or
  unobserved `TemporarySelf` (type 14) and other identities untouched.

## Build & Host Verification

Build the `arm64e` dylib (with `-Wl,-no_inits` and 4 KiB ad-hoc codesign):

```sh
python3 scripts/airdrop-compat/build.py out/airdrop-compat macos27 --pagesize 4096
```

Run the host ASan/UBSan and packaging test suite on macOS:

```sh
python3 tests/macos/test_airdrop_compat.py -v
```

Runtime kill-switches:
- Boot argument: `airdrop-compat=0` (prevents kernel injection via XNU patch)
- Live preference: `defaults write com.apple.rapport UnixnuAirdropCompatDisabled -bool true`
- Environment variable: `UNIXNU_AIRDROP_COMPAT_DISABLE=1`
