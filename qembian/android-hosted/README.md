# SymDroid

SymDroid brings Symbian back to life. It runs original Nokia firmware through Qembian's hosted EKA2 runtime, without QEMU.

- Application name: SymDroid
- Tagline: Bringing Symbian back to life.
- Version: 0.1.0
- Application id: `org.qembian.hosted` (kept so an update does not wipe imported firmware and user data)
- Creator: Muhammad Rohail Akhtar
- GitHub: https://github.com/Rohailghalib/SymDroid

The current devices are the Nokia 808 PureView and the Nokia N95 8GB. Each phone keeps its own firmware, storage, settings, and user data.

This project does not contain Nokia firmware. Keep firmware packs private.

## How it works

- One APK for Android 10+ (API 29) on arm64-v8a and armeabi-v7a. Two phone programs (Engine.kt): **native ARM32** and **translated**. The N95 uses `libsymbian-n95.so` / `libsymbian32-n95.so`.
- The screen: `libhostedgl.so` presents the guest picture. The N95 uses its software framebuffer and on-screen keypad.
- The firmware is never in the APK. Import a prepared pack zip from the home screen.
- Start Check runs the phone program's own preflight. Boot Device starts the selected phone.
- Technical logs live on Settings → Runtime Diagnostics and Logs.

## Build

```
tools/hosted/android/gl_deps.sh
python3 tools/hosted/htest.py --arch a64 --rom nokia-808-rm807 --build-only kn_efile
python3 tools/hosted/htest.py --arch a64 --rom 'nokia-n95-8gb-rm320@35.0.001-v05' --build-only kn_efile
(cd android-hosted && ./gradlew assembleRelease testDebugUnitTest)
```

The APK must contain `libsymbian.so` and `libsymbian-n95.so`, and must not contain firmware.

## Home screen

The launcher shows the SymDroid logo and name, a device dropdown, firmware status, Import Firmware, Start Check, Boot Device, and Settings. Light, Dark, and System Default themes are in Settings.

## Updates

On startup and from Settings, SymDroid checks `https://api.github.com/repos/Rohailghalib/SymDroid/releases/latest`. A newer semantic version shows release notes and a Download Update button. The app never installs an update by itself. A missing release or a network failure is reported without crashing.

## Licensing

Qembian and the reused components keep their original licenses. Nokia firmware, SDK files, and generated firmware packs stay outside any public APK.
