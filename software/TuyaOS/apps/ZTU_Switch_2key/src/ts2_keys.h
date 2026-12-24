#pragma once
/* Pure state machine. Time is unsigned, in clock ticks, including rollover. */
#ifndef TS2_MS
#define TS2_MS 1u
#endif
enum { TS2_NONE, TS2_DOUBLE, TS2_TRIPLE, TS2_LONG, TS2_SINGLE, TS2_MODE };
typedef struct {
    unsigned edge, down, up;
    unsigned char sampled, raw, ready, stable, clicks, blocked;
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
        unsigned char action = k->clicks == 1 ? TS2_SINGLE : (detached ? TS2_DOUBLE : TS2_NONE);
        k->clicks = 0;
        return action;
    }
    if (now - k->edge < 25u*TS2_MS) return TS2_NONE;
    if (!k->ready) {
        if (!pressed) k->ready = 1;
        return TS2_NONE;
    }
    if (pressed == k->stable) {
        if (pressed && now - k->down >= 10000u*TS2_MS) {
            k->blocked = 1;
            k->clicks = 0;
        }
        return TS2_NONE;
    }
    k->stable = pressed;
    if (pressed) {
        k->down = k->edge;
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
        if (++k->clicks < 3) return TS2_NONE;
        k->clicks = 0;
        return TS2_TRIPLE;
    }
    k->clicks = 0;
    if (k->blocked || duration >= 10000u*TS2_MS) return TS2_NONE;
    if (duration >= 4000u*TS2_MS) return TS2_MODE;
    if (detached) return duration <= 3000u*TS2_MS ? TS2_LONG : TS2_NONE;
    return TS2_NONE;
}
