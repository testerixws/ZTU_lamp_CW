#pragma once
/* Pure state machine. Time is unsigned, in clock ticks, including rollover. */
#ifndef TS2_MS
#define TS2_MS 1u
#endif
#include "ts2_feedback.h"
enum { TS2_NONE, TS2_DOUBLE, TS2_TRIPLE, TS2_LONG, TS2_SINGLE, TS2_MODE, TS2_RESET };
typedef struct {
    unsigned edge, down, up;
    unsigned char sampled, raw, ready, stable, clicks, blocked, hold;
} ts2_key_t;

static inline unsigned char ts2_key_poll(ts2_key_t *k, unsigned now,
                                        unsigned char pressed, unsigned char detached) {
    if (!k->sampled || pressed != k->raw) {
        k->sampled = 1;
        k->raw = pressed;
        k->edge = now;
    }
    /* Shorten only the pending Normal single. Once a burst is detected,
       keep the full interval so a slower third click stays suppressed. */
    unsigned gap = (!detached && k->clicks == 1 ? 180u : 350u) * TS2_MS;
    if (k->clicks && !k->stable && (pressed ? k->edge : now) - k->up >= gap) {
        unsigned char action = TS2_NONE;
        if (k->clicks == 1) action = TS2_SINGLE;
        if (detached && k->clicks == 2) action = TS2_DOUBLE;
        if (detached && k->clicks == 3) action = TS2_TRIPLE;
        k->clicks = 0;
        return action;
    }
    if (now - k->edge < 25u*TS2_MS) return TS2_NONE;
    if (!k->ready) {
        if (!pressed) k->ready = 1;
        return TS2_NONE;
    }
    /* Latch each threshold once. On release use the edge before debounce. */
    if (k->stable && !k->blocked) {
        unsigned held = (pressed ? now : k->edge) - k->down;
        if (held >= 10000u*TS2_MS) {
            k->hold = 10;
            k->blocked = 1;
            k->clicks = 0;
        } else if (held >= 5000u*TS2_MS) k->hold = 5;
    }
    /* Block rearming even on timer rollover during an extended hold. */
    if (k->stable && k->hold==10 && !ts2_window_open(k->down,10,pressed ? now : k->edge))
        k->hold=0;
    if (pressed == k->stable) return TS2_NONE;
    k->stable = pressed;
    if (pressed) {
        k->down = k->edge;
        k->hold = 0;
        k->blocked = 0;
        return TS2_NONE;
    }
    unsigned duration = k->edge - k->down;
    /* Normal: defer the first click and suppress the whole burst, including its tail. */
    if (!k->blocked && !detached && duration < 1500u*TS2_MS) {
        k->up = k->edge;
        k->clicks = k->clicks ? 2 : 1;
        return TS2_NONE;
    }
    if (!k->blocked && detached && duration < 600u*TS2_MS) {
        k->up = k->edge;
        /* Four or more: discard the entire burst after the quiet interval. */
        if (k->clicks < 4) ++k->clicks;
        return TS2_NONE;
    }
    k->clicks = 0;
    if (k->hold==10) return TS2_RESET;
    if (k->blocked) return TS2_NONE;
    if (k->hold==5) return ts2_window_open(k->down,5,k->edge) ? TS2_MODE : TS2_NONE;
    if (detached) return duration <= 3000u*TS2_MS ? TS2_LONG : TS2_NONE;
    return TS2_NONE;
}
