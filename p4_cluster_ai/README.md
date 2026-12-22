# ESP32-P4 Cluster AI — Needle-2 & Multi-Pico Split Inference (`p4_cluster_ai/`)

On-device 45M-parameter tool-calling LLM firmware ([`andrisgauracs/needle-2-esp32`](https://github.com/andrisgauracs/needle-2-esp32) adapted with ESP32-P4 128-bit RISC-V PIE SIMD kernels + SPI multi-Pico split-layer bus) plus Python host orchestrators and GPIO rail verification tools.

## Layout
- `firmware/` — ESP-IDF v6.1.1 firmware project (`components/needle/src/nd_pie_p4.S`, `nd_grammar.c`, `main/p4_spi_bus.c`, `tools_p4box.json`, `partitions.csv`, `build_p4_needle2.ps1`).
- `orchestrator/` — Multi-Pico bridge, benchmarks, and hardware rail tests (`pico_ai_orchestrator.py`, `p4_pico_bridge.py`, `bench_3picos.py`, `bench_3pico_split.py`, `check_2pico_rail.py`, `test_spi_rail.py`, `test_nuro_standalone.py`).

## Model Weights (Not Checked Into Git)
Download `needle2.cact` (~13.7 MB, CQ2-bit quantized) from [Cactus-Compute/needle2 on Hugging Face](https://huggingface.co/Cactus-Compute/needle2) and flash it to the `model` partition defined in `firmware/partitions.csv`.
