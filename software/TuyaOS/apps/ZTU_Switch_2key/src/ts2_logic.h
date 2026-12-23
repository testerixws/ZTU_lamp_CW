#pragma once
/* State is volatile until the NV layout is validated on the second board. */
typedef struct {
    unsigned char on, detached, relay;
} ts2_channel_t;

static inline void ts2_mode(ts2_channel_t *c, unsigned char detached) {
    c->detached = !!detached;
    c->relay = c->detached || c->on;
}

/* Return the explicit binding command, or -1 if nothing should be sent. */
static inline int ts2_command(ts2_channel_t channels[2], unsigned char ep, unsigned char cmd) {
    if (ep < 1 || ep > 2 || cmd > 2) return -1;
    ts2_channel_t *c = &channels[ep - 1];
    c->on = cmd == 2 ? !c->on : cmd;
    c->relay = c->detached || c->on;
    return c->detached ? c->on : -1;
}
