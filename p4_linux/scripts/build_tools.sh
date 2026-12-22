#!/usr/bin/env bash
set -euo pipefail

TC="${P4_TOOLCHAIN:-$HOME/p4-toolchain}/bin/riscv32-esp-linux-musl-"
CC="${TC}gcc"
AR="${TC}ar"
STRIP="${TC}strip"
STAGE="/mnt/e/papp_work/p4_linux_box/sd_stage/opt"
P4_CFLAGS="-Os -fPIE -march=rv32imac_zicsr_zifencei -mabi=ilp32"
P4_LDFLAGS="-pie -Wl,-z,max-page-size=0x10000 -Wl,-z,common-page-size=0x10000"

mkdir -p ~/p4-src "$STAGE/bin" "$STAGE/lib" "$STAGE/precompiled/include" "$STAGE/precompiled/lib"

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

echo "=== 1. Building GNU Bash 5.2.37 ==="
if [ ! -x "$STAGE/bin/bash" ]; then
    cd ~/p4-src
    if [ ! -d bash-5.2.37 ]; then
        curl -fSL https://ftp.gnu.org/gnu/bash/bash-5.2.37.tar.gz -o bash.tar.gz
        tar -xzf bash.tar.gz && rm -f bash.tar.gz
    fi
    cd bash-5.2.37
    make distclean >/dev/null 2>&1 || true
    CC="$CC" AR="$AR" RANLIB="${TC}ranlib" CFLAGS="$P4_CFLAGS -std=gnu17 -Wno-implicit-function-declaration" LDFLAGS="$P4_LDFLAGS" \
        ac_cv_func_setvbuf_reversed=no \
        bash_cv_job_control_missing=present \
        bash_cv_sys_named_pipes=present \
        bash_cv_func_sigsetjmp=present \
        ./configure \
            --host=riscv32-esp-linux-musl \
            --prefix=/sd/opt \
            --without-bash-malloc \
            --disable-nls \
            --disable-profiling
    make -j"$(nproc)" bash
    "$STRIP" --strip-unneeded bash
    verify_64k bash
    cp -v bash "$STAGE/bin/bash"
fi

echo "=== 1b. Building precompiled libp4box.a ==="
"$CC" $P4_CFLAGS -I"$STAGE/precompiled/include" \
    -c "$STAGE/precompiled/p4box_helpers.c" -o /tmp/p4box_helpers.o
"$AR" rcs "$STAGE/precompiled/lib/libp4box.a" /tmp/p4box_helpers.o
rm -f /tmp/p4box_helpers.o

echo "=== 2. Building SQLite3 CLI ==="
if [ ! -x "$STAGE/bin/sqlite3" ]; then
    cd ~/p4-src
    if [ ! -d sqlite-autoconf ]; then
        curl -fSL https://www.sqlite.org/2025/sqlite-amalgamation-3490100.zip -o sqlite.zip || \
        curl -fSL https://www.sqlite.org/2024/sqlite-amalgamation-3470200.zip -o sqlite.zip
        mkdir -p sqlite-autoconf
        python3 -c "import zipfile; zipfile.ZipFile('sqlite.zip').extractall('sqlite-autoconf')"
        rm -f sqlite.zip
    fi
    SDIR=$(find ~/p4-src/sqlite-autoconf -name sqlite3.c -printf '%h\n' | head -n 1)
    "$CC" $P4_CFLAGS -DSQLITE_THREADSAFE=1 -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_JSON1 \
        -I"$SDIR" "$SDIR/shell.c" "$SDIR/sqlite3.c" \
        $P4_LDFLAGS -lm -lpthread -ldl -o "$SDIR/sqlite3"
    "$STRIP" --strip-unneeded "$SDIR/sqlite3"
    verify_64k "$SDIR/sqlite3"
    cp -v "$SDIR/sqlite3" "$STAGE/bin/sqlite3"
    # Also precompile sqlite3.o into a static library for tcc/C tools!
    "$CC" $P4_CFLAGS -DSQLITE_THREADSAFE=1 -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_JSON1 \
        -c "$SDIR/sqlite3.c" -o "$SDIR/sqlite3.o"
    "$AR" rcs "$STAGE/precompiled/lib/libsqlite3.a" "$SDIR/sqlite3.o"
    cp -v "$SDIR/sqlite3.h" "$SDIR/sqlite3ext.h" "$STAGE/precompiled/include/"
fi

echo "=== 3. Building jq 1.7.1 ==="
if [ ! -x "$STAGE/bin/jq" ]; then
    cd ~/p4-src
    if [ ! -d jq-1.7.1 ]; then
        curl -fSL https://github.com/jqlang/jq/releases/download/jq-1.7.1/jq-1.7.1.tar.gz -o jq.tar.gz
        tar -xzf jq.tar.gz && rm -f jq.tar.gz
    fi
    cd jq-1.7.1
    make distclean >/dev/null 2>&1 || true
    CC="$CC" AR="$AR" RANLIB="${TC}ranlib" CFLAGS="$P4_CFLAGS -std=gnu17" LDFLAGS="$P4_LDFLAGS" \
        ./configure \
            --host=riscv32-esp-linux-musl \
            --prefix=/sd/opt \
            --with-oniguruma=builtin \
            --disable-docs \
            --disable-maintainer-mode \
            --enable-static --disable-shared
    make -j"$(nproc)"
    "$STRIP" --strip-unneeded jq
    verify_64k jq
    cp -v jq "$STAGE/bin/jq"
fi

echo "=== 4. Packing p4_sd_kit.tar.gz ==="
chmod +x "$STAGE/bin/"* "$STAGE/init.sh" "$STAGE/agents/"*.py "$STAGE/skills/py/"*.py
tar -czf /mnt/e/papp_work/p4_linux_box/p4_sd_kit.tar.gz -C /mnt/e/papp_work/p4_linux_box/sd_stage opt
ls -lh /mnt/e/papp_work/p4_linux_box/p4_sd_kit.tar.gz

echo "=== DONE: Staged binaries ==="
ls -lh "$STAGE/bin/"
ls -lh "$STAGE/precompiled/lib/"
