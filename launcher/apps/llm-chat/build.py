#!/usr/bin/env python3
"""llm-chat — build the LLM Chat PAPP.

    python apps/llm-chat/build.py
      -> build/apps/llm-chat/llm-chat.papp

Copy this folder to your repo, change the id in PAPP_MANIFEST and the name here,
and build against the SDK.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.dirname(os.path.dirname(HERE))          # winter_p4_launcher/
sys.path.insert(0, os.path.join(SDK, "papp-sdk", "tools"))

import papp_build  # noqa: E402

papp_build.build(
    "llm-chat",
    [os.path.join(HERE, "main.c"),
     os.path.join(SDK, "papp-sdk", "src", "crt0.c")],
    libc=True,
)