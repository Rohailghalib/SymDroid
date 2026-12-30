#!/usr/bin/env bash
# Builds N95 ecam.dll (src/adaptation/n95ecam): the S60 3rd CCamera API over the host bridge `camera`
# service, same name and uid 0x101fb4c3 as the firmware ECam.dll, so CAEENGINE / CamMojave stay original.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
SDK="${S60SDK:-$HOME/work/S60_3rd_FP1/Epoc32}"
GCC="${GCC14:-$HOME/gcc-builds/gcc-14.2.0}/bin/arm-none-symbianelf"
E2E="${ELF2E32:-$HOME/work/elf2e32_next/elf2e32_next_release}"
LIBDIR="$SDK/release/armv5/lib"
OUT="$ROOT/build/adaptation/n95ecam"; OBJ="$OUT/obj"
mkdir -p "$OUT" "$OBJ"
sed 's#"\.\.\\symcpp\.h"#<symcpp.h>#' "$SDK/include/gcce/gcce.h" > "$OBJ/gcce_fixed.h"
"$GCC-g++" -c -march=armv5t -marm -mthumb-interwork -mfloat-abi=soft -O2 -std=gnu++98 \
  -nostdinc -fexceptions -fno-rtti -fno-threadsafe-statics -fshort-wchar -fno-strict-aliasing -fno-builtin \
  -Wall -Wno-attributes -Wno-narrowing -Wno-return-local-addr -Wno-unused-variable -Wno-non-virtual-dtor \
  -D__SYMBIAN32__ -D__EPOC32__ -D__MARM__ -D__MARM_ARMV5__ -D__EABI__ -D__GCCE__ \
  -D__DLL__ -D_UNICODE -D__SUPPORT_CPP_EXCEPTIONS__ -DNDEBUG -D_UREL \
  -D__PRODUCT_INCLUDE__="\"$SDK/include/variant/symbian_os_v9.2.hrh\"" -include "$OBJ/gcce_fixed.h" \
  -I"$HERE/src" -I"$ROOT/src/standins/hostbridge" -I"$ROOT/src/adaptation/hbcamera/inc" \
  -I"$SDK/include" -I"$SDK/include/variant" -I"$SDK/include/gcce" \
  -o "$OBJ/n95ecam.o" "$HERE/src/n95ecam.cpp"
LIBGCC="$("$GCC-g++" -march=armv5t -mfloat-abi=soft -print-libgcc-file-name)"
SUPCXX="$(dirname "$GCC")/../arm-none-symbianelf/lib/libsupc++.a"
syms=$(awk '/@/ {print $1}' "$HERE/ecam.def" | paste -sd';' -)
echo "ECAM { global: $syms; local: *; };" > "$OBJ/ecam.vers"
name=ecam uid=0x101fb4c3
link="$name{000a0000}[${uid#0x}].dll"
LIBS="$OBJ/lib"; rm -rf "$LIBS"; mkdir -p "$LIBS"; ln -s "$LIBDIR"/* "$LIBS/"
# elf2e32 looks up import libraries by the uppercase DLL name
for d in euser ws32 fbscli scppnwdl drtaeabi dfpaeabi; do
  u=$(echo "$d" | tr a-z A-Z)
  [ -e "$LIBS/$d.dso" ] && ln -sfn "$d.dso" "$LIBS/$u.dso"
  [ -e "$LIBS/${d}{000a0000}.dso" ] && ln -sfn "${d}{000a0000}.dso" "$LIBS/${u}{000a0000}.dso"
done
dsos=()
for d in euser ws32 fbscli scppnwdl drtaeabi dfpaeabi; do dsos+=("$LIBDIR/$d.dso"); done
"$GCC-ld" --target1-abs --no-undefined -nostdlib -shared -Ttext 0x8000 -Tdata 0x400000 \
  --version-script "$OBJ/ecam.vers" --entry _E32Dll -u _E32Dll -soname "$link" \
  "$SDK/release/armv5/urel/edll.lib" "$OBJ/n95ecam.o" "$SDK/release/armv5/urel/usrt2_2.lib" \
  "${dsos[@]}" "$SUPCXX" "$LIBGCC" -o "$OBJ/$name.elf"
"$E2E" --elfinput="$OBJ/$name.elf" --output="$OUT/$name.dll" --targettype=DLL --linkas="$link" \
  --uid1=0x10000079 --uid2=0x1000008d --uid3="$uid" --sid="$uid" --vid=0x101fb657 --capability=All-TCB \
  --fpu=softvfp --definput="$HERE/ecam.def" --dso="$OBJ/$name.dso" \
  --libpath="$LIBS" --compressionmethod=none >"$OBJ/$name-e2e.log" 2>&1 || { cat "$OBJ/$name-e2e.log"; exit 1; }
grep -i "error\|warning" "$OBJ/$name-e2e.log" || true
ls -la "$OUT/$name.dll"
# CAEENGINE.DLL is XIP and its ECam thunks are bound at ROM build: also emit the blob + redirect
python3 "$HERE/blob.py"
