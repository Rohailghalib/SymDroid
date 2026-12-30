# Changelog

All notable SymDroid changes are recorded here.

## 0.1.0 — 2026-12-30

First documented SymDroid release.

### Added

- Project identity: SymDroid, "Bringing Symbian back to life."
- Android hosted runtime based on Qembian, able to run more than one Symbian phone from one app.
- Nokia 808 PureView RM-807 support using Belle FP2 firmware 113.010.1508.
- Nokia N95 8GB RM-320 support using S60 3rd Edition FP1 firmware 35.0.001-v05.
- Firmware import from a user-supplied QSPARSE pack zip. The APK stays firmware-free.
- Documentation for compilation, firmware preparation, import, and installation.
- Local release packaging notes. Public artifacts must not include proprietary firmware.

### Verified

- Nokia 808 PureView booted to the Belle home screen on a Xiaomi 14.
- Nokia N95 8GB reached the home screen; the keypad and Gallery were used.

### Not yet verified

- Internet page load
- Camera live preview
- Heard speaker audio

### Not included

- Nokia firmware, QSP packs, ROM images, FPSX/VPL files, and private SDKs
- Nokia N82 (planned, not implemented)
- A public firmware download
