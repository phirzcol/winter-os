#!/usr/bin/env bash
set -euo pipefail

TC="${P4_TOOLCHAIN:-$HOME/p4-toolchain}/bin/riscv32-esp-linux-musl-"
SYSROOT="$("${TC}gcc" -print-sysroot)"
STAGE="/mnt/e/papp_work/p4_linux_box/sd_stage/opt"
P4_CFLAGS="-Os -fPIE -march=rv32imac_zicsr_zifencei -mabi=ilp32"
P4_LDFLAGS="-pie -Wl,-z,max-page-size=0x10000 -Wl,-z,common-page-size=0x10000"

mkdir -p "$STAGE/bin" "$STAGE/lib/tcc/include" "$STAGE/sysroot/usr/include" "$STAGE/sysroot/usr/lib" "$STAGE/pylib" "$STAGE/agents" "$STAGE/precompiled"

verify_64k() {
    local bin="$1"
    local aligns
    aligns=$(readelf -lW "$bin" | awk '$1=="LOAD"{print $NF}' | sort -u | tr '\n' ' ')
    echo "[ELF] $bin -> LOAD aligns: $aligns"
    case "$aligns" in
        "0x10000 "|"0x10000") ;;
        *) echo "ERROR: $bin is NOT 64KiB aligned ($aligns)" >&2; exit 1 ;;
    esac
}

echo "=== 1. Patch & build tcc-riscv32 (64 KiB page size + musl sf interp) ==="
cd ~/p4-src/tcc-riscv32
sed -i 's/#define ELF_PAGE_SIZE 0x1000/#define ELF_PAGE_SIZE 0x10000/' riscv32-link.c
grep -n ELF_PAGE_SIZE riscv32-link.c
make clean >/dev/null 2>&1 || true
./configure \
    --cpu=riscv32 \
    --cross-prefix="$TC" \
    --config-musl \
    --elfinterp=/lib/ld-musl-riscv32-sf.so.1 \
    --prefix=/sd/opt \
    --sysroot=/sd/opt/sysroot \
    --crtprefix=/sd/opt/sysroot/usr/lib \
    --libpaths=/sd/opt/sysroot/usr/lib:/usr/lib:/lib \
    --extra-cflags="$P4_CFLAGS" \
    --extra-ldflags="$P4_LDFLAGS"

gcc -DC2STR conftest.c -o c2str.exe
./c2str.exe include/tccdefs.h tccdefs_.h
make -j"$(nproc)" tcc
"${TC}strip" --strip-unneeded tcc
verify_64k tcc
cp -v tcc "$STAGE/bin/tcc"
cp -r include/* "$STAGE/lib/tcc/include/"

# Build minimal libtcc1.a (compiler runtime helpers for RV32 soft-float / 64-bit div)
echo "=== 2. Stage musl sysroot headers + CRT + libgcc/libtcc1 ==="
rsync -a "$SYSROOT/usr/include/" "$STAGE/sysroot/usr/include/" 2>/dev/null || cp -a "$SYSROOT/usr/include/." "$STAGE/sysroot/usr/include/"
for f in crt1.o crti.o crtn.o Scrt1.o rcrt1.o libc.so libm.a libpthread.a librt.a libdl.a; do
    [ -e "$SYSROOT/usr/lib/$f" ] && cp -a "$SYSROOT/usr/lib/$f" "$STAGE/sysroot/usr/lib/" || true
    [ -e "$SYSROOT/lib/$f" ] && cp -a "$SYSROOT/lib/$f" "$STAGE/sysroot/usr/lib/" || true
done
LIBGCC="$("${TC}gcc" -march=rv32imac_zicsr_zifencei -mabi=ilp32 -print-libgcc-file-name)"
cp -a "$LIBGCC" "$STAGE/lib/tcc/libtcc1.a"
cp -a "$LIBGCC" "$STAGE/sysroot/usr/lib/libgcc.a"

# Also copy papp_abi.h into precompiled SDK headers so agents can reference/compile PAPP code!
if [ -f /mnt/e/papp_work/winter_p4_launcher/components/papp_abi/include/papp_abi.h ]; then
    mkdir -p "$STAGE/precompiled/papp_sdk/include"
    cp -a /mnt/e/papp_work/winter_p4_launcher/components/papp_abi/include/* "$STAGE/precompiled/papp_sdk/include/"
fi

echo "=== tcc + sysroot staged ==="
du -sh "$STAGE/bin/tcc" "$STAGE/lib/tcc" "$STAGE/sysroot"
