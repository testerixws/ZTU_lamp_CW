#pragma once
/* Show the threshold while held. Release does not restart the pattern. */
static u8 ts2_red(u8 *pattern,u32 start,u32 now,u8 on) {
    if ((*pattern)) {
        u32 elapsed=now-start;
        u8 count=(*pattern)==5 ? 5 : 6;
        for (u8 n=0;n<count;++n) {
            if (elapsed<150u*TS2_MS) return 0;
            elapsed-=150u*TS2_MS;
            u32 width=(count==5 && n>=3 ? 500u : 120u)*TS2_MS;
            if (elapsed<width) return 1;
            elapsed-=width;
        }
        if (elapsed<150u*TS2_MS) return 0;
        (*pattern)=0;
    }
    return on;
}
