#!/usr/bin/env bash
set -euo pipefail

STAGE="/mnt/e/papp_work/p4_linux_box/sd_stage/opt"
mkdir -p ~/p4-src "$STAGE/pylib"

cd ~/p4-src
if [ ! -d Python-3.14-Lib ]; then
    # Fetch official Python 3.14.x tarball (try 3.14.6, fallback 3.14.0)
    URL=""
    for ver in 3.14.6 3.14.5 3.14.4 3.14.3 3.14.2 3.14.1 3.14.0; do
        if curl -fsI "https://www.python.org/ftp/python/${ver}/Python-${ver}.tar.xz" >/dev/null 2>&1; then
            URL="https://www.python.org/ftp/python/${ver}/Python-${ver}.tar.xz"
            VER="$ver"
            break
        fi
    done
    if [ -n "$URL" ]; then
        echo "Downloading Python ${VER} Lib/..."
        curl -fSL "$URL" -o python314.tar.xz
        mkdir -p Python-3.14-Lib
        tar -xJf python314.tar.xz --strip-components=2 -C Python-3.14-Lib "Python-${VER}/Lib"
        rm -f python314.tar.xz
    else
        echo "Could not find Python 3.14 tarball; skipping"
        exit 0
    fi
fi

# Restore pruned stdlib modules to /sd/opt/pylib
for item in tomllib inspect.py typing.py configparser.py ipaddress.py http urllib logging csv.py dataclasses.py xml email; do
    if [ -e ~/p4-src/Python-3.14-Lib/"$item" ]; then
        cp -a ~/p4-src/Python-3.14-Lib/"$item" "$STAGE/pylib/"
    fi
done
du -sh "$STAGE/pylib"
ls "$STAGE/pylib"
