#pragma once
#include "ts2_logic.h"
/* Byte-only record. CRC-8/ATM covers the version and both channels. */
typedef struct { unsigned char detached, startup, last; } ts2_saved_channel_t;
typedef struct {
    unsigned char version;
    ts2_saved_channel_t ch[2];
    unsigned char crc;
} ts2_record_t;
static inline unsigned char ts2_crc(const ts2_record_t *r) {
    const unsigned char *p = (const unsigned char *)r;
    unsigned char v = 0;
    for (unsigned i=0; i<sizeof(*r)-1; ++i) {
        v ^= p[i];
        for (unsigned b=0;b<8;++b)
            v = (v << 1) ^ ((v & 128) ? 7 : 0);
    }
    return v;
}
static inline int ts2_start_valid(unsigned char value) {
    return value <= 2 || value == 255;
}
static inline int ts2_valid(const ts2_record_t *r) {
    if (r->version != 1 || r->crc != ts2_crc(r)) return 0;
    for (unsigned i=0;i<2;++i)
        if (r->ch[i].detached > 1 || r->ch[i].last > 1 || !ts2_start_valid(r->ch[i].startup)) return 0;
    return 1;
}
static inline void ts2_restore(ts2_channel_t *c, const ts2_saved_channel_t *s) {
    c->on = s->startup < 2 ? s->startup : (s->last ^ (s->startup == 2));
    ts2_mode(c,s->detached);
}
static inline void ts2_pack(ts2_record_t *r, const ts2_channel_t *c, const unsigned char *startup) {
    r->version = 1;
    for (unsigned i=0;i<2;++i) {
        r->ch[i].detached = c[i].detached;
        r->ch[i].startup = startup[i];
        r->ch[i].last = startup[i] >= 2 ? c[i].on : 0;
    }
    r->crc = ts2_crc(r);
}
