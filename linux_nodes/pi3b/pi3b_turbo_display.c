/*
 * pi3b_turbo_display.c — High-FPS XShm + ARM64 NEON TurboJPEG display streamer
 * for Winter-7 / Winter-5 / Tessa-S31 over wired USB-NCM (10.42.0.1:5910).
 *
 * Streams baseline YUV 4:2:2 JPEGs (16x8 MCU blocks -> 100% zero-copy direct
 * decode into ESP32-P4's 1024x600 / 1280x720 hardware JPEG engine!) and injects
 * sub-ms Touch / Mouse / Keyboard events directly into X11 :1 via XTest.
 *
 * Build on Pi3B:
 *   gcc -O3 -Wall -pthread pi3b_turbo_display.c -o /usr/local/bin/pi3b-turbo-display \
 *       -lX11 -lXext -lXtst -lturbojpeg
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <turbojpeg.h>

#define PTD_PORT        5910
#define PTD_MAGIC       "PTD1"
#define PTF_MAGIC       0x31465450u /* "PTF1" LE */

typedef struct __attribute__((packed)) {
    char     magic[4];
    uint16_t width;
    uint16_t height;
    uint8_t  quality;
    uint8_t  max_fps;
    uint8_t  subsample; /* 0 = 4:2:2 (P4 1024x600 direct!), 1 = 4:2:0 */
    uint8_t  flags;
    uint32_t reserved;
} ptd_hello_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t w;
    uint16_t h;
    uint32_t jpeg_len;
} ptf_hdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  type;     /* 1=ptr, 2=key, 3=cfg, 4=refresh, 5=ping */
    uint8_t  a;        /* ptr: buttons | key: down | cfg: quality */
    uint16_t b;        /* ptr: x       | cfg: max_fps */
    uint32_t c;        /* ptr: y       | key: keysym */
} ptd_ev_t;

static volatile sig_atomic_t g_quit = 0;
static void on_sig(int s) { (void)s; g_quit = 1; }

static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

static bool send_all(int fd, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    while (len > 0 && !g_quit) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                struct pollfd pfd = { .fd = fd, .events = POLLOUT };
                if (poll(&pfd, 1, 2000) <= 0) return false;
                continue;
            }
            return false;
        }
        if (n == 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return len == 0;
}

static bool recv_exact(int fd, void *buf, size_t len, int timeout_ms)
{
    uint8_t *p = (uint8_t *)buf;
    while (len > 0 && !g_quit) {
        struct pollfd pfd = { .fd = fd, .events = POLLIN };
        int pr = poll(&pfd, 1, timeout_ms);
        if (pr <= 0) return false;
        ssize_t n = recv(fd, p, len, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        p += n;
        len -= (size_t)n;
    }
    return len == 0;
}

/* Fast 64-bit hash over pixels (stride-sampled for ~0.4 ms on 1024x600) */
static uint64_t hash_frame(const uint8_t *data, int bytes_per_line, int h)
{
    uint64_t h1 = 14695981039346656037ULL;
    uint64_t h2 = 0x9e3779b97f4a7c15ULL;
    for (int y = 0; y < h; y++) {
        const uint64_t *row = (const uint64_t *)(data + (size_t)y * (size_t)bytes_per_line);
        int qwords = bytes_per_line / 8;
        for (int x = 0; x < qwords; x += 2) {
            uint64_t v = row[x];
            h1 ^= v;
            h1 *= 1099511628211ULL;
            if (x + 1 < qwords) h2 = (h2 ^ row[x + 1]) * 0xbf58476d1ce4e5b9ULL;
        }
    }
    return h1 ^ (h2 >> 17) ^ (h2 << 13);
}

static void handle_client(int cfd, const char *disp_name)
{
    int one = 1;
    setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    int sndbuf = 131072;
    setsockopt(cfd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));

    ptd_hello_t hi;
    if (!recv_exact(cfd, &hi, sizeof(hi), 3000) || memcmp(hi.magic, PTD_MAGIC, 4) != 0) {
        fprintf(stderr, "[ptd] invalid handshake\n");
        return;
    }

    int quality = (hi.quality >= 20 && hi.quality <= 95) ? hi.quality : 75;
    int max_fps = (hi.max_fps >= 1 && hi.max_fps <= 60) ? hi.max_fps : 35;
    int subsamp = (hi.subsample == 1) ? TJSAMP_420 : TJSAMP_422;

    Display *dpy = XOpenDisplay(disp_name);
    if (!dpy) {
        fprintf(stderr, "[ptd] XOpenDisplay(%s) failed\n", disp_name);
        return;
    }

    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);
    int dw = DisplayWidth(dpy, scr);
    int dh = DisplayHeight(dpy, scr);
    int cap_w = (hi.width > 0 && hi.width <= dw) ? hi.width : dw;
    int cap_h = (hi.height > 0 && hi.height <= dh) ? hi.height : dh;
    /* Align down to 16x8 for P4 HW JPEG direct path */
    cap_w &= ~15;
    cap_h &= ~7;
    if (cap_w < 64) cap_w = 64;
    if (cap_h < 64) cap_h = 64;

    XShmSegmentInfo shminfo;
    memset(&shminfo, 0, sizeof(shminfo));
    XImage *ximg = XShmCreateImage(dpy, DefaultVisual(dpy, scr), (unsigned)DefaultDepth(dpy, scr),
                                   ZPixmap, NULL, &shminfo, (unsigned)cap_w, (unsigned)cap_h);
    if (!ximg) {
        fprintf(stderr, "[ptd] XShmCreateImage failed\n");
        XCloseDisplay(dpy);
        return;
    }
    shminfo.shmid = shmget(IPC_PRIVATE, (size_t)ximg->bytes_per_line * (size_t)ximg->height, IPC_CREAT | 0600);
    if (shminfo.shmid < 0) {
        XDestroyImage(ximg);
        XCloseDisplay(dpy);
        return;
    }
    shminfo.shmaddr = ximg->data = (char *)shmat(shminfo.shmid, NULL, 0);
    shminfo.readOnly = False;
    XShmAttach(dpy, &shminfo);
    XSync(dpy, False);
    shmctl(shminfo.shmid, IPC_RMID, 0);

    int pixfmt = (ximg->bits_per_pixel == 32) ? TJPF_BGRX : TJPF_RGB;
    bool is_rgb565 = (ximg->bits_per_pixel == 16);
    uint8_t *rgb24_tmp = NULL;
    if (is_rgb565) {
        rgb24_tmp = (uint8_t *)malloc((size_t)cap_w * (size_t)cap_h * 3);
        pixfmt = TJPF_RGB;
    }

    tjhandle tj = tjInitCompress();
    unsigned long jpeg_cap = tjBufSize(cap_w, cap_h, subsamp);
    unsigned char *jpeg_buf = tjAlloc((int)jpeg_cap);

    fprintf(stderr, "[ptd] Client connected: %dx%d (X11 %dx%d bpp=%d) q=%d fps=%d subsamp=%s\n",
            cap_w, cap_h, dw, dh, ximg->bits_per_pixel, quality, max_fps,
            subsamp == TJSAMP_422 ? "4:2:2" : "4:2:0");

    uint8_t prev_btn = 0;
    uint64_t last_hash = 0;
    bool force_send = true;
    uint64_t next_frame_us = now_us();
    uint64_t stat_t0 = next_frame_us;
    uint32_t stat_frames = 0;
    uint64_t stat_bytes = 0;

    while (!g_quit) {
        /* 1. Drain any pending input events (non-blocking) */
        struct pollfd pfd = { .fd = cfd, .events = POLLIN };
        while (poll(&pfd, 1, 0) > 0) {
            if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) goto done;
            ptd_ev_t ev;
            if (!recv_exact(cfd, &ev, sizeof(ev), 100)) goto done;

            if (ev.type == 1) {
                /* Pointer move + button mask */
                int x = (int)ev.b;
                int y = (int)ev.c;
                XTestFakeMotionEvent(dpy, scr, x, y, CurrentTime);
                uint8_t changed = ev.a ^ prev_btn;
                if (changed & 0x01) XTestFakeButtonEvent(dpy, 1, (ev.a & 0x01) != 0, CurrentTime);
                if (changed & 0x02) XTestFakeButtonEvent(dpy, 3, (ev.a & 0x02) != 0, CurrentTime);
                if (changed & 0x04) XTestFakeButtonEvent(dpy, 2, (ev.a & 0x04) != 0, CurrentTime);
                if (ev.a & 0x08) {
                    XTestFakeButtonEvent(dpy, 4, True, CurrentTime);
                    XTestFakeButtonEvent(dpy, 4, False, CurrentTime);
                }
                if (ev.a & 0x10) {
                    XTestFakeButtonEvent(dpy, 5, True, CurrentTime);
                    XTestFakeButtonEvent(dpy, 5, False, CurrentTime);
                }
                prev_btn = ev.a & 0x07;
                XFlush(dpy);
            } else if (ev.type == 2) {
                /* Key event (X11 keysym) */
                KeyCode kc = XKeysymToKeycode(dpy, (KeySym)ev.c);
                if (kc != 0) {
                    XTestFakeKeyEvent(dpy, kc, ev.a != 0, CurrentTime);
                    XFlush(dpy);
                }
            } else if (ev.type == 3) {
                /* Live quality/FPS update */
                if (ev.a >= 20 && ev.a <= 95) quality = ev.a;
                if (ev.b >= 1 && ev.b <= 60) max_fps = ev.b;
                force_send = true;
            } else if (ev.type == 4) {
                force_send = true;
            }
        }

        /* 2. Frame pacing */
        uint64_t now = now_us();
        if (now < next_frame_us) {
            int wait_ms = (int)((next_frame_us - now) / 1000ULL);
            if (wait_ms > 8) wait_ms = 8;
            if (wait_ms < 1) wait_ms = 1;
            poll(&pfd, 1, wait_ms);
            continue;
        }
        uint64_t frame_iv = 1000000ULL / (uint64_t)max_fps;
        next_frame_us = now + frame_iv;

        /* 3. Zero-copy XShm capture */
        if (!XShmGetImage(dpy, root, ximg, 0, 0, AllPlanes)) {
            usleep(10000);
            continue;
        }

        uint64_t hval = hash_frame((const uint8_t *)ximg->data, ximg->bytes_per_line, cap_h);
        if (!force_send && hval == last_hash) {
            continue;
        }
        last_hash = hval;
        force_send = false;

        /* 4. Encode with ARM64 NEON TurboJPEG */
        const unsigned char *src = (const unsigned char *)ximg->data;
        int pitch = ximg->bytes_per_line;
        if (is_rgb565 && rgb24_tmp) {
            uint8_t *dst = rgb24_tmp;
            for (int y = 0; y < cap_h; y++) {
                const uint16_t *srow = (const uint16_t *)(ximg->data + (size_t)y * (size_t)ximg->bytes_per_line);
                for (int x = 0; x < cap_w; x++) {
                    uint16_t p = srow[x];
                    uint8_t r = (uint8_t)((p >> 11) & 0x1F);
                    uint8_t g = (uint8_t)((p >> 5)  & 0x3F);
                    uint8_t b = (uint8_t)(p & 0x1F);
                    *dst++ = (uint8_t)((r << 3) | (r >> 2));
                    *dst++ = (uint8_t)((g << 2) | (g >> 4));
                    *dst++ = (uint8_t)((b << 3) | (b >> 2));
                }
            }
            src = rgb24_tmp;
            pitch = cap_w * 3;
        }

        unsigned long jlen = jpeg_cap;
        if (tjCompress2(tj, src, cap_w, pitch, cap_h, pixfmt,
                        &jpeg_buf, &jlen, subsamp, quality,
                        TJFLAG_FASTDCT | TJFLAG_NOREALLOC) != 0) {
            fprintf(stderr, "[ptd] tjCompress2 error: %s\n", tjGetErrorStr());
            continue;
        }

        ptf_hdr_t hdr = {
            .magic = PTF_MAGIC,
            .w = (uint16_t)cap_w,
            .h = (uint16_t)cap_h,
            .jpeg_len = (uint32_t)jlen,
        };
        if (!send_all(cfd, &hdr, sizeof(hdr)) || !send_all(cfd, jpeg_buf, (size_t)jlen)) {
            break;
        }

        stat_frames++;
        stat_bytes += jlen;
        uint64_t tnow = now_us();
        if (tnow - stat_t0 >= 5000000ULL && stat_frames > 0) {
            double sec = (double)(tnow - stat_t0) / 1e6;
            fprintf(stderr, "[ptd] %.1f fps | avg %.1f KB/f | %.2f Mbps\n",
                    stat_frames / sec, (stat_bytes / 1024.0) / stat_frames,
                    (stat_bytes * 8.0) / sec / 1e6);
            stat_t0 = tnow;
            stat_frames = 0;
            stat_bytes = 0;
        }
    }

done:
    fprintf(stderr, "[ptd] Client disconnected\n");
    if (rgb24_tmp) free(rgb24_tmp);
    tjFree(jpeg_buf);
    tjDestroy(tj);
    XShmDetach(dpy, &shminfo);
    shmdt(shminfo.shmaddr);
    XDestroyImage(ximg);
    XCloseDisplay(dpy);
}

int main(int argc, char **argv)
{
    const char *disp_name = (argc > 1) ? argv[1] : ":1";
    int port = (argc > 2) ? atoi(argv[2]) : PTD_PORT;

    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { perror("socket"); return 1; }
    int reuse = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    sa.sin_addr.s_addr = INADDR_ANY;

    if (bind(lfd, (struct sockaddr *)&sa, sizeof(sa)) < 0) { perror("bind"); return 1; }
    if (listen(lfd, 4) < 0) { perror("listen"); return 1; }

    fprintf(stderr, "[ptd] Pi3B Turbo Display listening on 0.0.0.0:%d (DISPLAY=%s)\n", port, disp_name);

    while (!g_quit) {
        struct pollfd pfd = { .fd = lfd, .events = POLLIN };
        if (poll(&pfd, 1, 500) <= 0) continue;
        struct sockaddr_in ca;
        socklen_t cl = sizeof(ca);
        int cfd = accept(lfd, (struct sockaddr *)&ca, &cl);
        if (cfd < 0) continue;
        handle_client(cfd, disp_name);
        close(cfd);
    }

    close(lfd);
    return 0;
}
