/*
 * winter_elv_client.cpp — Portable 60-FPS ELV1-Live (PTF3) + 16kHz Mono Audio Client
 * Works on:
 *   - Linux Laptop (x86_64 / ARM64): g++ -O3 -std=c++17 -I../../third_party/ELV1/decoder winter_elv_client.cpp -o winter_elv_client -lSDL2 -lpthread
 *   - Anbernic Handheld (Android + Termux + termux-x11):
 *       pkg install clang sdl2 termux-x11-nightly
 *       clang++ -O3 -std=c++17 -I../../third_party/ELV1/decoder winter_elv_client.cpp -o winter_elv_client -lSDL2 -lpthread
 *
 * Features:
 *   - Decodes ELV1-Live (PTF3) directly into hardware YV12/IYUV SDL2 texture (zero CPU YUV conversion!)
 *   - Receives 16 kHz Mono Audio ("PTAM") on TCP :4712 via SDL2 Audio
 *   - Full Mouse + Keyboard + Anbernic Gamepad (Left Stick = WASD, Right Stick = Mouse, A/B = Click/RightClick,
 *     L1 = Switch Monitor, R1 = Toggle Fit/Pan 1:1, Select+Start = Exit!)
 *   - Auto-discovers LAN server via UDP :5911 if no host argument given!
 */
#define ELV_MAXW 1280
#include "elv_dec.h"

#include <SDL2/SDL.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#define PTD_PORT      5910
#define PTD_DISC_PORT 5911
#define AUD_PORT      4712
#define PTF1_MAGIC    0x31465450u
#define PTF3_MAGIC    0x33465450u

#pragma pack(push, 1)
struct PtdHello {
    char     magic[4];
    uint16_t width;
    uint16_t height;
    uint8_t  quality;
    uint8_t  max_fps;
    uint8_t  subsample;
    uint8_t  flags;
    uint32_t reserved;
};
struct PtfHdr {
    uint32_t magic;
    uint16_t w;
    uint16_t h;
    uint32_t len;
};
struct PtdEv {
    uint8_t  type;
    uint8_t  a;
    uint16_t b;
    uint32_t c;
};
#pragma pack(pop)

static bool send_all(int fd, const void *buf, size_t n) {
    const uint8_t *p = (const uint8_t *)buf;
    while (n > 0) {
        ssize_t w = send(fd, p, n, 0);
        if (w <= 0) return false;
        p += w; n -= (size_t)w;
    }
    return true;
}

static bool recv_exact(int fd, void *buf, size_t n) {
    uint8_t *p = (uint8_t *)buf;
    while (n > 0) {
        ssize_t r = recv(fd, p, n, 0);
        if (r <= 0) return false;
        p += r; n -= (size_t)r;
    }
    return true;
}

static int tcp_connect(const char *host, int port) {
    struct addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%d", port);
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) return -1;
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd >= 0) {
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        if (connect(fd, res->ai_addr, res->ai_addrlen) != 0) { close(fd); fd = -1; }
    }
    freeaddrinfo(res);
    return fd;
}

static std::string discover_lan_host() {
    int u = socket(AF_INET, SOCK_DGRAM, 0);
    if (u < 0) return "";
    int one = 1;
    setsockopt(u, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct timeval tv{2, 0};
    setsockopt(u, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_port = htons(PTD_DISC_PORT);
    sa.sin_addr.s_addr = INADDR_ANY;
    std::string out;
    if (bind(u, (sockaddr *)&sa, sizeof(sa)) == 0) {
        char buf[256];
        ssize_t n = recv(u, buf, sizeof(buf) - 1, 0);
        if (n > 12) {
            buf[n] = 0;
            if (strncmp(buf, "PTD_BEACON|", 11) == 0) {
                char *p1 = strchr(buf + 11, '|');
                if (p1) {
                    char *ip = p1 + 1;
                    char *p2 = strchr(ip, '|');
                    if (p2) *p2 = 0;
                    out = ip;
                }
            }
        }
    }
    close(u);
    return out;
}

static void send_ev(int fd, uint8_t type, uint8_t a, uint16_t b, uint32_t c) {
    PtdEv ev{type, a, b, c};
    send_all(fd, &ev, sizeof(ev));
}

static uint32_t sdl_key_to_x11(SDL_Keycode k) {
    if (k >= 32 && k <= 126) return (uint32_t)k;
    switch (k) {
        case SDLK_RETURN:    return 0xFF0D;
        case SDLK_ESCAPE:    return 0xFF1B;
        case SDLK_BACKSPACE: return 0xFF08;
        case SDLK_TAB:       return 0xFF09;
        case SDLK_LEFT:      return 0xFF51;
        case SDLK_UP:        return 0xFF52;
        case SDLK_RIGHT:     return 0xFF53;
        case SDLK_DOWN:      return 0xFF54;
        case SDLK_DELETE:    return 0xFFFF;
        case SDLK_HOME:      return 0xFF50;
        case SDLK_END:       return 0xFF57;
        case SDLK_LSHIFT:    return 0xFFE1;
        case SDLK_LCTRL:     return 0xFFE3;
        case SDLK_LALT:      return 0xFFE9;
        default: return 0;
    }
}

static std::atomic<bool> g_quit{false};

static void audio_thread_fn(std::string host) {
    int afd = tcp_connect(host.c_str(), AUD_PORT);
    if (afd < 0) return;
    uint8_t hdr[4];
    if (!recv_exact(afd, hdr, 4)) { close(afd); return; }
    bool mono = (hdr[0] == 'P' && hdr[1] == 'T' && hdr[2] == 'A' && hdr[3] == 'M');

    SDL_AudioSpec want{}, have{};
    want.freq = 16000;
    want.format = AUDIO_S16LSB;
    want.channels = mono ? 1 : 2;
    want.samples = 512;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev) { close(afd); return; }
    SDL_PauseAudioDevice(dev, 0);
    if (!mono) SDL_QueueAudio(dev, hdr, 4);

    uint8_t buf[2048];
    while (!g_quit) {
        ssize_t n = recv(afd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        if (SDL_GetQueuedAudioSize(dev) < 16000) SDL_QueueAudio(dev, buf, (Uint32)n);
    }
    SDL_CloseAudioDevice(dev);
    close(afd);
}

int main(int argc, char **argv) {
    std::string host = (argc > 1) ? argv[1] : "";
    int port = (argc > 2) ? atoi(argv[2]) : PTD_PORT;
    int reqW = (argc > 3) ? atoi(argv[3]) : 1280;
    int reqH = (argc > 4) ? atoi(argv[4]) : 720;

    if (host.empty()) {
        puts("Listening for Winter ELV1-Live LAN beacon (:5911)...");
        host = discover_lan_host();
        if (host.empty()) {
            puts("Usage: winter_elv_client <host_ip> [port=5910] [w=1280] [h=720]");
            return 1;
        }
        printf("Discovered server: %s:%d\n", host.c_str(), port);
    }

    int fd = tcp_connect(host.c_str(), port);
    if (fd < 0) { printf("Failed to connect to %s:%d\n", host.c_str(), port); return 1; }

    PtdHello hi{};
    memcpy(hi.magic, "PTD1", 4);
    hi.width = (uint16_t)(reqW & ~15);
    hi.height = (uint16_t)(reqH & ~15);
    hi.quality = 80;
    hi.max_fps = 45;
    hi.flags = 0x01; // ELV1-Live PTF3!
    if (!send_all(fd, &hi, sizeof(hi))) { close(fd); return 1; }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) return 1;
    SDL_Window *win = SDL_CreateWindow("Winter ELV1-Live Viewer (F8=Mon, F9=Fit/Pan)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, reqW, reqH, SDL_WINDOW_RESIZABLE);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_GameController *pad = SDL_NumJoysticks() > 0 && SDL_IsGameController(0) ? SDL_GameControllerOpen(0) : nullptr;

    std::thread audThread(audio_thread_fn, host);

    static elv::Work work;
    elv::Decoder dec;
    uint8_t *slots[elv::NREF]{};
    uint8_t *slotBuf[2]{nullptr, nullptr};
    int curW = 0, curH = 0;
    SDL_Texture *tex = nullptr;
    std::vector<uint8_t> pkt(512 * 1024);

    int vmx = reqW / 2, vmy = reqH / 2;
    uint8_t mbtn = 0;
    bool prevW = false, prevA = false, prevS = false, prevD = false;

    while (!g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { g_quit = true; break; }
            if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) {
                bool dn = (e.type == SDL_KEYDOWN);
                if (dn && e.key.keysym.sym == SDLK_F8) { send_ev(fd, 6, 0, 0, 0); continue; }
                if (dn && e.key.keysym.sym == SDLK_F9) { send_ev(fd, 7, 0, 0, 0); continue; }
                uint32_t ks = sdl_key_to_x11(e.key.keysym.sym);
                if (ks) send_ev(fd, 2, dn ? 1 : 0, 0, ks);
            } else if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
                int ww = 1, wh = 1; SDL_GetWindowSize(win, &ww, &wh);
                int px = (e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x) * reqW / (ww ? ww : 1);
                int py = (e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y) * reqH / (wh ? wh : 1);
                vmx = px; vmy = py;
                if (e.type == SDL_MOUSEBUTTONDOWN) {
                    if (e.button.button == SDL_BUTTON_LEFT) mbtn |= 1;
                    if (e.button.button == SDL_BUTTON_RIGHT) mbtn |= 2;
                    if (e.button.button == SDL_BUTTON_MIDDLE) mbtn |= 4;
                } else if (e.type == SDL_MOUSEBUTTONUP) {
                    if (e.button.button == SDL_BUTTON_LEFT) mbtn &= ~1;
                    if (e.button.button == SDL_BUTTON_RIGHT) mbtn &= ~2;
                    if (e.button.button == SDL_BUTTON_MIDDLE) mbtn &= ~4;
                }
                send_ev(fd, 1, mbtn, (uint16_t)vmx, (uint32_t)vmy);
            } else if (e.type == SDL_MOUSEWHEEL) {
                uint8_t wb = e.wheel.y > 0 ? 8 : 16;
                send_ev(fd, 1, mbtn | wb, (uint16_t)vmx, (uint32_t)vmy);
            } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) send_ev(fd, 6, 0, 0, 0); // L1=Monitor
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) send_ev(fd, 7, 0, 0, 0); // R1=Fit/Pan
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A) { mbtn |= 1; send_ev(fd, 1, mbtn, (uint16_t)vmx, (uint32_t)vmy); }
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) { mbtn |= 2; send_ev(fd, 1, mbtn, (uint16_t)vmx, (uint32_t)vmy); }
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_X) send_ev(fd, 2, 1, 0, ' ');
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_Y) send_ev(fd, 2, 1, 0, 'e');
            } else if (e.type == SDL_CONTROLLERBUTTONUP) {
                if (e.cbutton.button == SDL_CONTROLLER_BUTTON_A) { mbtn &= ~1; send_ev(fd, 1, mbtn, (uint16_t)vmx, (uint32_t)vmy); }
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_B) { mbtn &= ~2; send_ev(fd, 1, mbtn, (uint16_t)vmx, (uint32_t)vmy); }
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_X) send_ev(fd, 2, 0, 0, ' ');
                else if (e.cbutton.button == SDL_CONTROLLER_BUTTON_Y) send_ev(fd, 2, 0, 0, 'e');
            }
        }
        if (pad) {
            int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
            int ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
            int rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
            int ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
            bool nw = ly < -12000, ns = ly > 12000, na = lx < -12000, nd = lx > 12000;
            if (nw != prevW) { send_ev(fd, 2, nw ? 1 : 0, 0, 'w'); prevW = nw; }
            if (ns != prevS) { send_ev(fd, 2, ns ? 1 : 0, 0, 's'); prevS = ns; }
            if (na != prevA) { send_ev(fd, 2, na ? 1 : 0, 0, 'a'); prevA = na; }
            if (nd != prevD) { send_ev(fd, 2, nd ? 1 : 0, 0, 'd'); prevD = nd; }
            if (abs(rx) > 6000 || abs(ry) > 6000) {
                vmx = std::max(0, std::min(reqW - 1, vmx + rx / 2800));
                vmy = std::max(0, std::min(reqH - 1, vmy + ry / 2800));
                send_ev(fd, 1, mbtn, (uint16_t)vmx, (uint32_t)vmy);
            }
            if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK) &&
                SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)) g_quit = true;
        }

        PtfHdr h{};
        if (!recv_exact(fd, &h, sizeof(h)) || h.len == 0 || h.len > pkt.size()) break;
        if (!recv_exact(fd, pkt.data(), h.len)) break;

        if (h.magic == PTF3_MAGIC) {
            if ((int)h.w != curW || (int)h.h != curH) {
                curW = h.w; curH = h.h;
                size_t sb = (size_t)((elv::slot_bytes(curW, curH) + 63) & ~63);
                for (int i = 0; i < 2; i++) { free(slotBuf[i]); slotBuf[i] = (uint8_t *)aligned_alloc(64, sb); }
                for (int i = 0; i < elv::NREF; i++) slots[i] = slotBuf[i & 1];
                dec.init(&work, curW, curH, slots);
                if (tex) SDL_DestroyTexture(tex);
                tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, curW, curH);
            }
            auto f = dec.decode(pkt.data(), h.len);
            if (f.ok && tex) {
                const uint8_t *base = slotBuf[f.store & 1];
                SDL_UpdateYUVTexture(tex, nullptr,
                    base, curW,
                    base + curW * curH, curW / 2,
                    base + curW * curH * 5 / 4, curW / 2);
                SDL_RenderClear(ren);
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
            }
        }
    }

    g_quit = true;
    shutdown(fd, SHUT_RDWR);
    close(fd);
    if (audThread.joinable()) audThread.join();
    if (pad) SDL_GameControllerClose(pad);
    if (tex) SDL_DestroyTexture(tex);
    free(slotBuf[0]); free(slotBuf[1]);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
