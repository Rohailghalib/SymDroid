# Contributing to SymDroid

SymDroid is maintained by Muhammad Rohail Akhtar. Source: https://github.com/Rohailghalib/SymDroid

## Before you change anything

- Read [README.md](README.md), [FIRMWARE.md](FIRMWARE.md), and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Keep Qembian license and copyright notices intact. Do not relicense Qembian files.
- Build on Linux (WSL2 Ubuntu is the documented host). Windows checkouts can break shell scripts with CRLF line endings.

## Firmware and secrets

Do not add any of the following to a commit, pull request, issue attachment, or public APK:

- Nokia or Sony Ericsson firmware, flash archives, FPSX, VPL, DCP, C0R, ROM images
- QSP / QSPARSE packages or firmware zips
- Private SDKs (S60, Symbian^3, PDK)
- Signing keys, keystores, passwords, tokens, `local.properties`, or machine-specific SDK paths

Users supply their own firmware. Describe conversion steps; do not attach the converted packs.

If you accidentally stage a proprietary or secret file, unstage it and rotate any exposed credential. Do not force-push secrets into history.

## Code and notices

- Preserve existing copyright headers.
- Qembian's `LICENSE` file is the licensing map: MIT by default, with EPL-1.0 and GPL-2.0-or-later exceptions named there.
- Third-party sources fetched at build time keep their own licenses.
- New SymDroid documentation in this tree should stay accurate. Claim a device or feature only after it has been observed.

## Device claims

Verified for 0.1.0:

- Nokia 808 PureView RM-807 Belle FP2 113.010.1508 boots to the Belle home screen on a Xiaomi 14
- Nokia N95 8GB RM-320 S60 3rd FP1 35.0.001-v05 reaches the home screen; keypad and Gallery were used

Not yet verified: internet page load, camera live preview, heard speaker audio.

Nokia N82 is planned and not implemented.

## Pull requests

1. Keep changes focused.
2. Do not commit `output/`, `roms/`, `build/`, firmware packs, or SDK trees.
3. Update CHANGELOG.md when the change is user-visible.
4. Say which phone and firmware you tested, and which checks you did not run.

## Reporting problems

Include the Android phone model, ABI, page size, Symbian device id, firmware version, and whether the APK contained firmware (it should not). Do not attach firmware dumps.
