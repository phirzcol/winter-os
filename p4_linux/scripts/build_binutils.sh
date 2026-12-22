#!/usr/bin/env bash
set -euo pipefail

TC="${P4_TOOLCHAIN:-$HOME/p4-toolchain}/bin/riscv32-esp-linux-musl-"
export PATH="${P4_TOOLCHAIN:-$HOME/p4-toolchain}/bin:$PATH"
CC="${TC}gcc"
AR="${TC}ar"
RANLIB="${TC}ranlib"
STRIP="${TC}strip"
STAGE="/mnt/e/papp_work/p4_linux_box/sd_stage/opt"
P4_CFLAGS="-Os -fPIE -march=rv32imac_zicsr_zifencei -mabi=ilp32"
P4_LDFLAGS="-pie -Wl,-z,max-page-size=0x10000 -Wl,-z,common-page-size=0x10000"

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

mkdir -p ~/p4-src "$STAGE/bin"
cd ~/p4-src
if [ ! -d binutils-2.43.1 ]; then
    curl -fSL https://ftp.gnu.org/gnu/binutils/binutils-2.43.1.tar.xz -o binutils.tar.xz
    tar -xJf binutils.tar.xz && rm -f binutils.tar.xz
fi

rm -rf ~/p4-src/binutils-build
mkdir -p ~/p4-src/binutils-build
cd ~/p4-src/binutils-build

CC="$CC" AR="$AR" RANLIB="$RANLIB" \
CFLAGS="$P4_CFLAGS" LDFLAGS="$P4_LDFLAGS" \
../binutils-2.43.1/configure \
    --host=riscv32-esp-linux-musl \
    --target=riscv32-esp-linux-musl \
    --prefix=/mnt/opt \
    --with-sysroot=/mnt/opt/sysroot \
    --disable-nls \
    --disable-werror \
    --disable-gprof \
    --disable-gprofng \
    --disable-gdb \
    --disable-gold \
    --disable-sim \
    --disable-doc \
    --enable-deterministic-archives

make -j"$(nproc)" MAKEINFO=true all-ld all-gas all-binutils
for b in ld/ld-new gas/as-new binutils/ar binutils/strip-new binutils/readelf binutils/objdump; do
    "$STRIP" --strip-unneeded "$b"
    verify_64k "$b"
done

cp -v ld/ld-new "$STAGE/bin/ld"
cp -v gas/as-new "$STAGE/bin/as"
cp -v binutils/ar "$STAGE/bin/ar"
cp -v binutils/strip-new "$STAGE/bin/strip"
cp -v binutils/readelf "$STAGE/bin/readelf"
cp -v binutils/objdump "$STAGE/bin/objdump"
ls -lh "$STAGE/bin/ld" "$STAGE/bin/as" "$STAGE/bin/ar" "$STAGE/bin/strip"
