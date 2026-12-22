import json
import subprocess
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = 8080
MAX_W = 854
MAX_H = 480
FPS = 24
AUDIO_RATE = 22050  # 44.1 KB/s mono 16-bit PCM (low bandwidth, easy I2S)

def get_direct_url(yt_url: str) -> str:
    cmd = [
        "yt-dlp",
        "-f", "best[height<=480][ext=mp4]/best[height<=480]/best",
        "-g",
        yt_url,
    ]
    return subprocess.check_output(cmd, text=True).strip().splitlines()[0]

class RelayHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        qs = urllib.parse.parse_qs(parsed.query)

        # 1. Search endpoint: /search?q=esp32+p4
        if parsed.path == "/search":
            query = qs.get("q", [""])[0]
            if not query:
                self.send_error(400, "Missing q")
                return
            cmd = [
                "yt-dlp",
                f"ytsearch8:{query}",
                "--flat-playlist",
                "-J",
            ]
            raw = json.loads(subprocess.check_output(cmd, text=True))
            results = [
                {"id": e["id"], "title": e.get("title", ""), "dur": e.get("duration", 0)}
                for e in raw.get("entries", [])
            ]
            payload = json.dumps(results).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)

        # 2. Video stream (Multipart MJPEG): /video?v=<id>
        elif parsed.path == "/video":
            vid = qs.get("v", [""])[0]
            if not vid:
                self.send_error(400, "Missing v")
                return
            direct = get_direct_url(f"https://youtube.com{vid}")
            self.send_response(200)
            self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
            self.end_headers()

            # Scale to fit 854x480, enforce even dimensions for hardware JPEG decoder
            vf = (
                f"fps={FPS},"
                f"scale='min({MAX_W},iw)':'min({MAX_H},ih)':force_original_aspect_ratio=decrease,"
                f"pad=ceil(iw/2)*2:ceil(ih/2)*2"
            )
            ff_cmd = [
                "ffmpeg", "-re", "-i", direct,
                "-an", "-vf", vf,
                "-c:v", "mjpeg", "-q:v", "7",
                "-f", "mpjpeg", "-boundary_tag", "frame",
                "pipe:1",
            ]
            proc = subprocess.Popen(ff_cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            try:
                while chunk := proc.stdout.read(16384):
                    self.wfile.write(chunk)
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                proc.terminate()

        # 3. Audio stream (Raw 16-bit LE PCM): /audio?v=<id>
        elif parsed.path == "/audio":
            vid = qs.get("v", [""])[0]
            if not vid:
                self.send_error(400, "Missing v")
                return
            direct = get_direct_url(f"https://youtube.com{vid}")
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.end_headers()

            ff_cmd = [
                "ffmpeg", "-re", "-i", direct,
                "-vn", "-ac", "1", "-ar", str(AUDIO_RATE),
                "-f", "s16le", "pipe:1",
            ]
            proc = subprocess.Popen(ff_cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            try:
                while chunk := proc.stdout.read(4096):
                    self.wfile.write(chunk)
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                proc.terminate()
        else:
            self.send_error(404)

if __name__ == "__main__":
    print(f"YouTube 480p Relay listening on 0.0.0.0:{PORT}")
    ThreadingHTTPServer(("0.0.0.0", PORT), RelayHandler).serve_forever()
