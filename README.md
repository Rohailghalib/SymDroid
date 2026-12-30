# SymDroid

**Bringing Symbian back to life.**

SymDroid runs original Nokia Symbian firmware on an Android phone through Qembian's hosted EKA2 runtime. Version **0.1.0**.

- Creator: Muhammad Rohail Akhtar
- Source: https://github.com/Rohailghalib/SymDroid

This repository does **not** contain Nokia firmware, QSP packages, ROM images, FPSX/VPL flash files, or private SDKs. You must supply firmware from a phone or archive that you own. Local firmware packs prepared for testing stay on the owner's machine and are not for public upload.

## Device support

Verified on a Xiaomi 14 (`23127PN0CG`, `arm64-v8a`, 4 KB pages, Android 17). No root, bootloader unlock, or flashing was used.

### Verified

| Phone | Firmware | Result |
|---|---|---|
| Nokia 808 PureView RM-807 | Belle FP2 `113.010.1508` | Booted to the Belle home screen |
| Nokia N95 8GB RM-320 | S60 3rd Edition FP1 `35.0.001-v05` | Reached the home screen; the keypad and Gallery were used |

### Not yet verified

These were **not** confirmed on the last phone test:

- Internet page load
- Camera live preview
- Heard speaker audio

### Experimental

No additional Symbian phones are claimed as experimental Android targets in 0.1.0. Other Qembian device models exist upstream; they are outside this Android release until they boot in SymDroid.

Host phones other than the Xiaomi 14 are untested for this release. The runtime expects Android 10 or newer, 4 KB memory pages, and `arm64-v8a` or `armeabi-v7a`.

### Planned

| Phone | Status |
|---|---|
| Nokia N82 | Planned. Not implemented. |

## What you need

### Android phone

- Android 10 or newer
- 4 KB memory pages (`adb shell getconf PAGE_SIZE` should print `4096`)
- `arm64-v8a`, or `armeabi-v7a` on a phone that can run 32-bit code
- About 1.5 GB free storage for imported firmware and the first run
- USB debugging if you install with `adb`

### Build machine

Build on WSL2 Ubuntu (or another Linux amd64 host). A Windows Git checkout can convert shell scripts to CRLF and break the Linux build.

Required tools, matching the Qembian revision this project uses:

- Python 3
- OpenJDK 17
- Android SDK platform 36, build-tools, NDK `28.2.13676358`
- Podman (or Docker with `ENGINE=docker`)
- GCC 14.2 `arm-none-symbianelf`
- Nokia S60 3rd Edition FP1 SDK (private; you must obtain it yourself)
- Nokia Symbian^3 SDK (private; you must obtain it yourself)
- `elf2e32_next`
- GnuPoc `rcomp` and `uidcrc`
- mtools
- git, curl

Qembian fetches its own pinned third-party sources at build time (`sources.lock` in the release source tree). Nokia firmware and SDKs are never fetched by those scripts.

## Compilation

Build from the finished SymDroid release source tree, the multi-device Android app based on the combined worktree. Do not build 0.1.0 from the older primary checkout `D:\SymDroid\qembian`.

Local release source, once the Android app update is finished:

- WSL: `/home/mrroh/qembian-wt-symdroid-b0c0`
- That tree was created from `/home/mrroh/qembian-wt-combined-7e69`

After a cleaned public upload, clone https://github.com/Rohailghalib/SymDroid and build from the repository source root.

These commands assume that Linux tree. Adjust paths to your machine. Keep `HOME`, SDK locations, and the Android SDK in your own environment; do not commit them.

```bash
export ANDROID_HOME="$HOME/Android/Sdk"
export ANDROID_NDK="$HOME/Android/Sdk/ndk/28.2.13676358"
# Local unfinished tree, after the release app worker finishes:
cd /home/mrroh/qembian-wt-symdroid-b0c0
# After the public upload:
# cd SymDroid



# One-time Qembian host setup (pinned sources, kernel, host tools)
scripts/fetch.sh
scripts/setup-epocroot.sh
scripts/build-hosttools.sh
scripts/build-kernel.sh
```

Import **your** firmware first (see [Firmware preparation](#firmware-preparation) and [FIRMWARE.md](FIRMWARE.md)). Then build each phone.

### Nokia 808 PureView

```bash
# from the finished release source tree
python3 tools/import_index.py build --device nokia-808-rm807
SYBORG_DEVICE=nokia-808-rm807 src/khr/build.sh --device nokia-808-rm807
python3 tools/device.py build nokia-808-rm807 --kernel
python3 tools/device.py build nokia-808-rm807 --variant camera-hostbridge

mkdir -p build/seeds/nokia-808-rm807
python3 tools/device.py drive-image nokia-808-rm807 --kind nvmem --out build/seeds/nokia-808-rm807/nvmemory.img
python3 tools/device.py drive-image nokia-808-rm807 --kind nvmem2 --out build/seeds/nokia-808-rm807/nvmemory2.img

tools/hosted/android/gl_deps.sh
python3 tools/hosted/htest.py --arch arm --rom nokia-808-rm807 --build-only kn_efile
python3 tools/hosted/htest.py --arch a64 --rom nokia-808-rm807 --build-only kn_efile
```

The C: seed is a copy of the firmware user-data image. The E: seed is a blank sparse image. The phone formats a new E: on first boot.

### Nokia N95 8GB

The verified language pack is `35.0.001-v05`. Do not rename a v05 pack to v13. If your archive has a different language pack, inventory it and use the matching overlay.

```bash
# from the finished release source tree
ROM='nokia-n95-8gb-rm320@35.0.001-v05'
python3 tools/import_index.py build --device "$ROM"
SYBORG_DEVICE="$ROM" src/khr/build.sh --device "$ROM"
python3 tools/device.py build "$ROM" --variant camera-hostbridge

mkdir -p "build/seeds/$ROM"
python3 tools/device.py drive-image "$ROM" --kind nvmem --out "build/seeds/$ROM/nvmemory.img"
python3 tools/device.py drive-image "$ROM" --kind nvmem2 --out "build/seeds/$ROM/nvmemory2.img"

python3 tools/hosted/htest.py --arch a64 --rom "$ROM" --build-only kn_efile
python3 tools/hosted/htest.py --arch arm --rom "$ROM" --build-only kn_efile
```

### Android APK

The N95 `kn_efile` files must already exist before the APK build:

- `build/hosted/htest/a64/nokia-n95-8gb-rm320@35.0.001-v05/t/kn_efile` becomes `libsymbian-n95.so`
- `build/hosted/htest/dev/nokia-n95-8gb-rm320@35.0.001-v05/t/kn_efile` becomes `libsymbian32-n95.so`

```bash
# from the finished release source tree
tools/hosted/android/m1.sh build
```

The release APK is written under `android-hosted/app/build/outputs/apk/release/` in that source tree. The APK contains no firmware. On an ARM64-only phone the app uses the translated engine. `libsymbian32.so` is the native ARM32 engine and is used only where the phone can execute AArch32 code.

The release source tree currently uses application id `org.qembian.hosted` and version name `0.1.0`. Install commands below use that id; if a later APK changes the id, use the id printed by `aapt dump badging`.

## Firmware preparation

Nokia firmware is proprietary. Convert **your** flash files on your own machine. Full steps are in [FIRMWARE.md](FIRMWARE.md).

Summary:

1. Obtain the flash files for a phone and software version you own.
2. Import them into Qembian's git-ignored ROM store (`tools/fw/store.py import`).
3. Identify and inventory the set (`tools/device.py identify`, `tools/fw/inventory.py`).
4. Compose the hybrid ROM (`tools/device.py build`).
5. Create C: and E: seed images (`tools/device.py drive-image`).
6. Pack QSPARSE (`.qsp`) files plus `manifest.json` with `tools/hosted/android/firmware_pack.py`.
7. Zip the pack directory for on-phone import.

Expected zip names for the current app:

- `nokia-808-rm807.zip`
- `nokia-n95-8gb-rm320.zip`

The pack format is QSPARSE version 1 with `manifest.json` format `1`. Keep that structure.

## Import

The APK never includes firmware. Import a pack you built, or a pack you keep privately.

1. Install the APK (see [Installation](#installation)).
2. Open SymDroid / the hosted app.
3. Choose the phone (Nokia 808 PureView or Nokia N95 8GB).
4. Tap **Import firmware** and pick that phone's zip.
5. Wait until import finishes. Each phone keeps firmware and translated code in its own directory.
6. Stop the running phone before switching devices.

ADB push is an alternative after the app has created its import directory:

```bat
adb shell am start -n org.qembian.hosted/.MainActivity
adb push manifest.json /sdcard/Android/data/org.qembian.hosted/files/import/<device-id>/
adb push rom /sdcard/Android/data/org.qembian.hosted/files/import/<device-id>/rom
adb push seed /sdcard/Android/data/org.qembian.hosted/files/import/<device-id>/seed
adb push gl /sdcard/Android/data/org.qembian.hosted/files/import/<device-id>/gl
adb shell am start -n org.qembian.hosted/.MainActivity --es action import
```

Push `manifest.json` last. Directories created only by `adb` can be unreadable to the app on some phones.

The N95 screen is 240x320 and uses the on-screen keypad. The 808 screen is 360x640 and uses touch.

## Installation

1. Unlock the Android phone and leave the screen on.
2. Confirm the device:

```bat
adb devices
adb shell getprop ro.product.model
adb shell getconf PAGE_SIZE
```

3. Install the APK:

```bat
adb install -r --user current D:\SymDroid\output\release\SymDroid-v0.1.0.apk
```

Build that APK from the finished release source tree. Do not install a firmware-bundled private test APK.

4. Import firmware as described above.
5. Start the phone from the app, or:

```bat
adb shell am start -n org.qembian.hosted/.MainActivity --es action boot
```

6. Optional logs:

```bat
adb pull /sdcard/Android/data/org.qembian.hosted/files/run ./device-run
```

Do not flash the Android phone, unlock the bootloader, or change developer settings beyond USB debugging required for `adb`.

## Licensing

Qembian and the reused components keep their original licenses. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and `qembian/LICENSE`.

Nokia firmware, Nokia SDK files, and generated firmware packs stay outside any public APK or public source tree.

## Documentation

- [FIRMWARE.md](FIRMWARE.md) — conversion, packing, and import
- [CONTRIBUTING.md](CONTRIBUTING.md)
- [CHANGELOG.md](CHANGELOG.md)
- [ROADMAP.md](ROADMAP.md)
- [RELEASE_NOTES.md](RELEASE_NOTES.md)
- [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
