#pragma once
/* Show the threshold while held. Release does not restart the pattern. */
static u8 ts2_red(u8 *pattern,u32 start,u32 now,u8 on) {
    if (*pattern) {
        u32 elapsed=now-start;
        u8 count=*pattern==5 ? 5 : 6;
        for (u8 n=0;n<count;++n) {
            if (elapsed<150u*TS2_MS) return 0;
            elapsed-=150u*TS2_MS;
            u32 width=(count==5 && n>=3 ? 500u : 120u)*TS2_MS;
            if (elapsed<width) return 1;
            elapsed-=width;
        }
        if (elapsed<150u*TS2_MS) return 0;
        *pattern=0;
    }
    return on;
}

static inline u32 ts2_signal_start(u32 down,u8 hold) {
    return down + hold*1000u*TS2_MS;
}

/* Probe the same pattern as the LED without changing the displayed state. */
static inline u8 ts2_window_open(u32 down,u8 hold,u32 edge) {
    ts2_red(&hold,ts2_signal_start(down,hold),edge,0);
    return hold!=0;
}
