#!/usr/bin/env python3
"""Cluster Fractal — live distributed Mandelbrot stress demo using PAPP_IF_CLST.
    python apps/cluster_mandel/build.py  -> build/apps/cluster_mandel/cluster_mandel.papp"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "papp-sdk", "tools"))
import papp_build  # noqa: E402

papp_build.build("cluster_mandel", [os.path.join(HERE, "main.c")], libc=True)
