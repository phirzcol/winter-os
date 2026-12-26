# ELV1 Codec Integration Roadmap (Winter OS — P4 / S31 / PC)

Reference repo: https://github.com/emresurucu/ELV1 (MIT license; Opus CELT audio under BSD).

## 3-Part Tie-In (One Shared Decoder Core)

### 1. Universal `elv_player.papp` (SD Film Player)
- Replace slow software MPEG / FFmpeg-H.264 playback with ELV1's self-contained, zero-heap C++ decoder (`decoder/elv_dec.h`).
- Dual-core pipeline (`ELV_ROW_WORKER`) + ESP32-P4 PIE (`xesppie`) / S31 (`xespv`) SIMD for IDCT, deblocking & YUV->RGB565 + hardware PPA scaling to panel (7" `1024x600`, 5" `1280x720`, S31 `800x480`).
- Target: solid **30 FPS** at `800x448` / `960x540` / `1024x576` with synced Opus audio (~195–260 MB/hr).

### 2. GUI PC-Side Converter (Windows Desktop App)
- Drag-and-drop `.mp4` / `.mkv` / `.avi` (or URL) -> outputs `.elv` ready for `/sd/videos/`.
- Board presets: **Winter-7 (1024x576 / 800x448)**, **Winter-5 (960x540 / 800x448)**, **Tessa-S31 (800x448)**.
- Quality / bitrate slider, audio toggle, multi-threaded `elvenc` backend, live FPS & ETA progress bar, and optional direct USB/SD push.

### 3. Real-Time ELV1-Live Mode for VNC & `yt_relay` (Solving the P4<->C6 Wi-Fi Bridge Bottleneck)
- **Problem**: MJPEG / TightJPEG VNC uses **7–20 Mbps** during scrolling/video, saturating the P4<->C6 SDIO Wi-Fi bridge.
- **Solution**: Run the **exact same ELV1 decoder** in zero-B-frame **IPPP low-latency mode**:
  - **Only 2 reference frame slots** (~1.5 MB PSRAM instead of 12 slots / 6.5–11 MB).
  - **Skip-first desktop shortcut**: AVX2/memcmp 16x16 macroblock diffing skips 70–95% of unchanged desktop blocks in `< 0.3 ms` (1-bit SKIP flag), beating VNC dirty-rect tiling.
  - **Fast P-frame encode on PC**: Skip 8-frame B-pyramid, full RDO, and S3 cycle-retry passes; multi-threaded diamond ME + 16x16/8x8 partitions hits **~4–12 ms/frame (80–250 FPS)** on a desktop PC.
  - **Bandwidth**: **0.4–1.5 Mbps** (20x–40x smaller than MJPEG) — well under the P4<->C6 bridge ceiling while keeping crisp text and smooth 30 FPS video/scrolling.
  - **Bonus**: `pc_tools/yt_relay` can also transcode live streams to ELV1-Live instead of heavy JPEG/MPEG frames.
