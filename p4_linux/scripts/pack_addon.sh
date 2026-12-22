#!/usr/bin/env bash
set -euo pipefail

STAGE="/mnt/e/papp_work/p4_linux_box/sd_stage/opt"
chmod +x "$STAGE/bin/"* "$STAGE/init.sh" "$STAGE/agents/"*.py "$STAGE/skills/py/"*.py

# Clean stray nested dir if any
rm -rf "$STAGE/pylib/Python-3.14-Lib" 2>/dev/null || true

tar -czf /mnt/e/papp_work/p4_linux_box/p4_binutils_addon.tar.gz \
    -C /mnt/e/papp_work/p4_linux_box/sd_stage \
    opt/init.sh \
    opt/bin/ld opt/bin/as opt/bin/ar opt/bin/strip opt/bin/readelf opt/bin/objdump opt/bin/p4cc \
    opt/agents/p4_agent_box.py \
    opt/precompiled/include/p4box_helpers.h \
    opt/precompiled/lib/libp4box.a \
    opt/skills/src/hello_p4.c \
    opt/pylib

ls -lh /mnt/e/papp_work/p4_linux_box/p4_binutils_addon.tar.gz
