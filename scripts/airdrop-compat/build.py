#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Build and stage the macOS rapportd same-Apple-ID AirDrop compatibility dylib."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parent


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("target", choices=("macos27",))
    parser.add_argument("--pagesize", type=int, choices=(4096, 16384),
                        default=None,
                        help="Codesign page size in bytes (4096 or 16384; defaults to UNIXNU_PAGE_SIZE or 4096)")
    args = parser.parse_args()
    if args.pagesize is None:
        raw_ps = os.environ.get("UNIXNU_PAGE_SIZE", "4096").strip() or "4096"
        try:
            args.pagesize = int(raw_ps)
        except ValueError:
            parser.error(f"invalid UNIXNU_PAGE_SIZE={raw_ps!r} (expected 4096 or 16384)")
        if args.pagesize not in (4096, 16384):
            parser.error(f"invalid UNIXNU_PAGE_SIZE={args.pagesize} (expected 4096 or 16384)")

    out = args.output.resolve()
    (out / "lib").mkdir(parents=True, exist_ok=True)

    sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
    dylib = out / "lib/libunixnu_airdrop_compat.dylib"
    dylib_tmp = out / f"lib/.libunixnu_airdrop_compat.dylib.tmp.{os.getpid()}"
    try:
        subprocess.run(
            [
                "xcrun",
                "--sdk",
                "macosx",
                "clang++",
                "-std=c++17",
                "-target",
                "arm64e-apple-macos27.0",
                "-isysroot",
                sdk,
                "-dynamiclib",
                "-install_name",
                "/usr/lib/libunixnu_airdrop_compat.dylib",
                "-Os",
                "-fobjc-arc",
                "-fvisibility=hidden",
                "-fstack-protector-strong",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wl,-no_inits",
                "-Wl,-fatal_warnings",
                "-framework",
                "Foundation",
                "-framework",
                "CoreFoundation",
                "-framework",
                "Security",
                str(ROOT / "AirdropCompat.mm"),
                "-o",
                str(dylib_tmp),
            ],
            check=True,
        )
        subprocess.run(
            [
                "codesign",
                "--force",
                "--sign",
                "-",
                "--pagesize",
                str(args.pagesize),
                "--identifier",
                "org.unixnu.airdrop-compat",
                str(dylib_tmp),
            ],
            check=True,
        )
        subprocess.run(["codesign", "--verify", "--strict", str(dylib_tmp)], check=True)
        detail = subprocess.run(
            ["codesign", "--display", "--verbose=4", str(dylib_tmp)],
            check=True,
            capture_output=True,
            text=True,
        ).stderr
        match = re.search(r"^CDHash=([0-9a-f]{40})$", detail, re.M)
        if not match:
            raise SystemExit("signed AirDrop compat dylib has no CDHash")
        dylib_sha256 = hashlib.sha256(dylib_tmp.read_bytes()).hexdigest()
        os.replace(dylib_tmp, dylib)
    except BaseException:
        dylib_tmp.unlink(missing_ok=True)
        raise

    report = {
        "built": True,
        "target": args.target,
        "page_size": args.pagesize,
        "cdhash": match[1],
        "files": {
            "lib/libunixnu_airdrop_compat.dylib": dylib_sha256,
        },
    }
    report_tmp = out / f".report.json.tmp.{os.getpid()}"
    try:
        report_tmp.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        os.replace(report_tmp, out / "report.json")
    except BaseException:
        report_tmp.unlink(missing_ok=True)
        raise


if __name__ == "__main__":
    main()
