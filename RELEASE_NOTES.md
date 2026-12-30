# SymDroid 0.1.0 release notes

**Bringing Symbian back to life.**

- Version: 0.1.0
- Creator: Muhammad Rohail Akhtar
- Project: https://github.com/Rohailghalib/SymDroid
- Date: 2026-12-30 (Asia/Riyadh)

This note describes the 0.1.0 documentation and local packaging. It is not a GitHub release.

## What 0.1.0 is

SymDroid runs original Nokia Symbian firmware on Android through Qembian's hosted EKA2 runtime. The Android package is firmware-free. You import a firmware pack that you prepared from flash files you own.

## Verified

On a Xiaomi 14:

- Nokia 808 PureView RM-807, Belle FP2 113.010.1508, booted to the Belle home screen
- Nokia N95 8GB RM-320, S60 3rd Edition FP1 35.0.001-v05, reached the home screen; the keypad and Gallery were used

## Not yet verified

- Internet page load
- Camera live preview
- Heard speaker audio

## Planned

- Nokia N82 is planned and not implemented

## Firmware

Nokia firmware is proprietary. This release does not include firmware, QSP packages, ROM images, FPSX, VPL, or private SDKs.

Users must supply their own firmware. Follow [FIRMWARE.md](FIRMWARE.md). Local packs prepared for the owner's review are not for public upload.

The QSP packaging format and `manifest.json` structure are unchanged:

- QSPARSE1 `.qsp` files
- `manifest.json` format 1
- 808 pack id `nokia-808-rm807`, variant `camera-hostbridge`
- N95 pack id `nokia-n95-8gb-rm320`, variant `camera-hostbridge`, firmware `35.0.001-v05`

## APK

The local review folder contains `SymDroid-v0.1.0.apk`. It is firmware-free. Package name is still `org.qembian.hosted`, version name `0.1.0`. Build 0.1.0 from the finished release source tree, not from the older primary checkout `D:\SymDroid\qembian`. This note is not a GitHub release.

## Install

See [README.md](README.md) for compilation, firmware preparation, import, and installation.

## License

Qembian license and copyright notices are preserved. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and `qembian/LICENSE`.
