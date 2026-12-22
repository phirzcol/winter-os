#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    LX_TILT_CLICK = 1, LX_TILT_DRAG_CHANGE = 2,
    LX_TILT_HOME_DOWN = 4, LX_TILT_HOME_UP = 8,
};

typedef struct {
    bool raw, down, active, wait_release, long_sent, pending, second, dragging;
    int64_t change_at, down_at, released_at;
} lx_tilt_button_t;

static inline unsigned lx_tilt_button_update(lx_tilt_button_t *b, bool raw, bool active, int64_t now)
{
    unsigned events = 0;
    if (active != b->active) {
        b->active = active;
        b->pending = b->second = b->dragging = false;
        b->wait_release = raw || b->down;
    }
    if (b->pending && !b->down && now - b->released_at > 350000) {
        b->pending = false;
        if (active && !b->dragging) events |= LX_TILT_CLICK;
    }
    if (raw != b->raw) { b->raw = raw; b->change_at = now; }
    if (raw != b->down && now - b->change_at >= 40000) {
        b->down = raw;
        if (raw) {
            b->down_at = now;
            b->long_sent = false;
            b->second = b->pending && now - b->released_at <= 350000;
        } else if (b->long_sent) {
            events |= LX_TILT_HOME_UP;
        } else if (active && !b->wait_release) {
            if (b->second) {
                b->pending = false;
                b->dragging = !b->dragging;
                events |= LX_TILT_DRAG_CHANGE;
            } else {
                b->pending = true;
                b->released_at = now;
            }
        }
    }
    if (!raw && !b->down) b->wait_release = false;
    if (b->down && !b->long_sent && now - b->down_at >= 900000) {
        b->long_sent = true;
        b->pending = false;
        if (b->dragging) { b->dragging = false; events |= LX_TILT_DRAG_CHANGE; }
        events |= LX_TILT_HOME_DOWN;
    }
    return events;
}
