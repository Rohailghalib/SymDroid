# Firmware conversion and import

Nokia firmware is proprietary. SymDroid does not ship firmware, QSP packages, ROM images, FPSX files, VPL files, or private SDKs. You must supply flash files from a phone or archive that you own.

Local packs used for the owner's testing stay on the owner's machine. They are **not** for public upload, not for GitHub, and not for a public APK.

## What stays private

Keep these off any public source tree, release page, or shared APK:

- Nokia flash archives and extracted files (`*.fpsx`, `*.vpl`, `*.dcp`, `*.C0R`, language packs, UDA images)
- Composed ROM images (`hybrid.img`, `*.rofs`)
- Drive seeds (`nvmemory.img`, `nvmemory2.img`)
- QSPARSE packs (`*.qsp`) and the zip files that contain them
- Nokia S60 and Symbian^3 SDKs

The public APK is firmware-free. A private all-in-one APK built with `-PbundleRom` carries proprietary firmware and must not be published.

## Verified firmware identities

These are the sets that were used for the verified phone results. Compare your files with `sha256sum` where a hash is known. Language and customer images vary by region.

### Nokia 808 PureView RM-807, Belle FP2 113.010.1508

Qembian documents the core image:

| File | SHA-256 |
|---|---|
| `RM-807_113.010.1508_79u_prd.core.fpsx` | `0087c148cbeebd7a0fd1f8a119d8233d8189c8a4e78ff26a571598c24d5f5c4d` |

The verified local set also used language pack ROFS2 `04.01`, customer variant ROFS3 `C00.01`, and UDA `U11.01`. `tools/device.py identify` reported MATCH `nokia-808-rm807`.

### Nokia N95 8GB RM-320, S60 3rd FP1 35.0.001

Qembian documents:

| File | SHA-256 |
|---|---|
| `RM-320_35.0.001_PR.C0R` | `018dc62b2378801d26aa86e76e019236c57ac756925dc00a99b354f5ecbccf95` |
| `RM-320_35.0.001_PR.v13` | `9797555aa695f7424bd8fe5f1aaf918ea35da628f01bdaeef7f80f1073212a86` |

The verified Android boot used language pack **v05**, overlay `nokia-n95-8gb-rm320@35.0.001-v05`. The documented v13 pack was not present. Do not rename v05 to v13.

## Conversion steps

Run these on Linux, from the Qembian tree. Replace paths with your own firmware directory.

### 1. Import flash files into the ROM store

The store lives in `roms/` and is git-ignored.

```bash
# from the finished SymDroid release source tree, not the older primary checkout
tools/fw/identify.py /path/to/your-flash-files
tools/fw/store.py import /path/to/your-flash-files
```

808 files belong under `roms/RM-807/113.010.1508/`. N95 files belong under `roms/RM-320/35.0.001/`.

### 2. Identify and inventory

```bash
python3 tools/device.py identify /path/to/extracted-or-store-dir
tools/fw/inventory.py --device nokia-808-rm807
# or, for the verified N95 overlay:
tools/fw/inventory.py --device 'nokia-n95-8gb-rm320@35.0.001-v05'
```

`identify` must MATCH the profile. `device.py build` refuses a mismatch. Patch addresses are valid only for the exact firmware build.

### 3. Compose the hybrid ROM

```bash
python3 tools/import_index.py build --device nokia-808-rm807
SYBORG_DEVICE=nokia-808-rm807 src/khr/build.sh --device nokia-808-rm807
python3 tools/device.py build nokia-808-rm807 --kernel
python3 tools/device.py build nokia-808-rm807 --variant camera-hostbridge
```

N95:

```bash
ROM='nokia-n95-8gb-rm320@35.0.001-v05'
python3 tools/import_index.py build --device "$ROM"
SYBORG_DEVICE="$ROM" src/khr/build.sh --device "$ROM"
python3 tools/device.py build "$ROM" --variant camera-hostbridge
```

This produces composed images under `build/roms/`. Those images contain proprietary firmware bytes.

### 4. Create drive seeds

```bash
mkdir -p build/seeds/nokia-808-rm807
python3 tools/device.py drive-image nokia-808-rm807 --kind nvmem --out build/seeds/nokia-808-rm807/nvmemory.img
python3 tools/device.py drive-image nokia-808-rm807 --kind nvmem2 --out build/seeds/nokia-808-rm807/nvmemory2.img
```

Use the matching ROM id for the N95, including the `@35.0.001-v05` overlay when that is the firmware you inventoried.

The C: seed is the firmware user-data image. The E: seed is a blank sparse image. These are factory images, not a drive set captured after the first-boot wizard.

### 5. Pack QSPARSE files

`tools/hosted/android/firmware_pack.py` writes the existing pack format. Do not invent a different layout.

```bash
python3 tools/hosted/android/firmware_pack.py \
  --rom nokia-808-rm807 \
  --variant camera-hostbridge \
  --out build/android-hosted/pack/nokia-808-rm807

python3 tools/hosted/android/firmware_pack.py \
  --rom 'nokia-n95-8gb-rm320@35.0.001-v05' \
  --variant camera-hostbridge \
  --out build/android-hosted/pack/nokia-n95-8gb-rm320
```

After packing the N95 overlay, the app device id in `manifest.json` must be `nokia-n95-8gb-rm320`. The last phone test imported the N95 `camera-hostbridge` ROM, with C: and E: seeds present.

## Pack format

Each pack is a directory with:

- `manifest.json` (`format`: 1)
- `rom/*.qsp` composed ROM and ROFS
- `rom/gen/*.qsp` reply table
- `seed/*.qsp` C: and E: seeds
- `gl/*.qsp` GL identity (and EGL configs on the 808)

QSPARSE (little endian): magic `QSPARSE1`, `u64` apparent size, `u32` block size, then records `(u64 offset, u64 length, bytes)` in increasing offset order, ended by a record of length 0 at offset = apparent size.

`manifest.json` fields used by the app:

- `format`, `rom`, `variant`, `args`
- `files[]` with `name`, `size`, `pack`, `pack_size`
- `gl.args`, `gl.screen`
- `keys[]`
- optional `firmware` (N95 pack records `35.0.001-v05`)

Paths in `args` use `@ROM@/` and `@SEED@/`. The app rewrites those to its private directories.

### Nokia 808 pack contents

- ROM id: `nokia-808-rm807`
- Variant: `camera-hostbridge`
- Screen: `360x640`
- Files: `rom/hybrid-camera-hostbridge.img`, `rom/hybrid-camera-hostbridge.img.rofs`, `rom/gen/isi-replies-hosted.tab`, `seed/nvmemory.img`, `seed/nvmemory2.img`, `gl/gl-identity.txt`, `gl/egl-configs.txt`

### Nokia N95 8GB pack contents

- ROM id: `nokia-n95-8gb-rm320`
- Variant: `camera-hostbridge`
- Screen: `240x320`
- Files: `rom/hybrid-camera-hostbridge.img`, `rom/hybrid-camera-hostbridge.img.rofs`, `rom/gen/isi-replies-hosted.tab`, `seed/nvmemory.img`, `seed/nvmemory2.img`, `gl/gl-identity.txt`

## Zip for import

The app imports a zip, not a raw Nokia download. A zip that contains `.vpl`, `.fpsx`, or `.dcp` is rejected.

```bash
cd build/android-hosted/pack
zip -r nokia-808-rm807.zip nokia-808-rm807
zip -r nokia-n95-8gb-rm320.zip nokia-n95-8gb-rm320
```

The zip may hold `manifest.json` and the `.qsp` files at the zip root or inside one folder.

## Import on the phone

1. Install the firmware-free APK.
2. Open the app and choose the phone.
3. Tap **Import firmware**.
4. Pick `nokia-808-rm807.zip` or `nokia-n95-8gb-rm320.zip`.
5. Wait for import to finish, then boot.

Each phone keeps its firmware under its own app directory. Stop the running phone before switching.

ADB alternative, after the app has created the import folder:

```bat
adb shell am start -n org.qembian.hosted/.MainActivity
adb push <pack-dir>\manifest.json /sdcard/Android/data/org.qembian.hosted/files/import/<device-id>/manifest.json
```

Push every `.qsp` file listed in the manifest, then push `manifest.json` last. Then start import from the app.

Current local application id is `org.qembian.hosted`. If a 0.1.0 APK changes the id, use the new id in these paths.

## Local owner packs

Private QSP packs for the two verified devices may exist on the owner's machine for testing. They preserve the format above. They must not be committed, attached to a GitHub release, or uploaded with the public source tree.
