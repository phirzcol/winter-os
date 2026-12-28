#pragma once
/*
 * Preferences.h — Lightweight SD-backed key-value persistence for Micro Theft ESP32 (.papp).
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

class Preferences {
    struct Entry {
        char key[16];
        uint8_t len;
        uint8_t val[32];
    };
    static constexpr int MAX_ENTRIES = 16;
    static constexpr uint32_t MAGIC = 0x4D544531u; /* "MTE1" */

    Entry _e[MAX_ENTRIES];
    int _n = 0;
    char _path[64] = "/sd/apps/micro_theft_prefs.bin";

    int find(const char *k) const {
        for (int i = 0; i < _n; i++)
            if (strcmp(_e[i].key, k) == 0) return i;
        return -1;
    }

    void save() const {
        FILE *f = fopen(_path, "wb");
        if (!f) return;
        uint32_t hdr[2] = { MAGIC, (uint32_t)_n };
        fwrite(hdr, sizeof(hdr), 1, f);
        if (_n > 0) fwrite(_e, sizeof(Entry), (size_t)_n, f);
        fclose(f);
    }

    void load() {
        _n = 0;
        FILE *f = fopen(_path, "rb");
        if (!f) return;
        uint32_t hdr[2] = { 0, 0 };
        if (fread(hdr, sizeof(hdr), 1, f) == 1 && hdr[0] == MAGIC && hdr[1] <= (uint32_t)MAX_ENTRIES) {
            _n = (int)hdr[1];
            if (_n > 0 && fread(_e, sizeof(Entry), (size_t)_n, f) != (size_t)_n) _n = 0;
        }
        fclose(f);
    }

    int ensure(const char *k) {
        int idx = find(k);
        if (idx >= 0) return idx;
        if (_n >= MAX_ENTRIES) return -1;
        idx = _n++;
        memset(&_e[idx], 0, sizeof(Entry));
        strncpy(_e[idx].key, k, sizeof(_e[idx].key) - 1);
        return idx;
    }

 public:
    bool begin(const char *ns, bool readOnly = false) {
        (void)readOnly;
        snprintf(_path, sizeof(_path), "/sd/apps/%s_prefs.bin", ns ? ns : "mtesp32");
        load();
        return true;
    }

    bool isKey(const char *k) const { return find(k) >= 0; }

    bool getBool(const char *k, bool def = false) const {
        int i = find(k);
        return (i >= 0 && _e[i].len >= 1) ? (_e[i].val[0] != 0) : def;
    }
    void putBool(const char *k, bool v) {
        int i = ensure(k);
        if (i < 0) return;
        _e[i].len = 1;
        _e[i].val[0] = v ? 1 : 0;
        save();
    }

    uint8_t getUChar(const char *k, uint8_t def = 0) const {
        int i = find(k);
        return (i >= 0 && _e[i].len >= 1) ? _e[i].val[0] : def;
    }
    void putUChar(const char *k, uint8_t v) {
        int i = ensure(k);
        if (i < 0) return;
        _e[i].len = 1;
        _e[i].val[0] = v;
        save();
    }

    size_t getBytes(const char *k, void *buf, size_t maxLen) const {
        int i = find(k);
        if (i < 0 || !buf || maxLen == 0) return 0;
        size_t n = _e[i].len < maxLen ? _e[i].len : maxLen;
        memcpy(buf, _e[i].val, n);
        return n;
    }
    size_t putBytes(const char *k, const void *buf, size_t len) {
        int i = ensure(k);
        if (i < 0 || !buf) return 0;
        if (len > sizeof(_e[i].val)) len = sizeof(_e[i].val);
        _e[i].len = (uint8_t)len;
        memcpy(_e[i].val, buf, len);
        save();
        return len;
    }
};
