#pragma once
/* Only for the already reprogrammed TLSR8656F512 board. No repair or radio. */
static void bench_hex(u32 value,u8 digits) {
    char buf[9];
    buf[digits]=0;
    while (digits) {
        buf[--digits]="0123456789ABCDEF"[value&15];
        value>>=4;
    }
    ts2_log(buf);
}

static const char *bench_sector(u32 base) {
    u8 page[64], all_zero=1, all_ff=1;
    for (unsigned off=0;off<4096;off+=sizeof(page)) {
        flash_read_page(base+off,sizeof(page),page);
        for (unsigned j=0;j<sizeof(page);++j) {
            if (page[j]) all_zero=0;
            if (page[j]!=0xff) all_ff=0;
        }
    }
    return all_zero ? "ALL_00" : all_ff ? "ALL_FF" : "OTHER";
}

static void bench_flash_probe(void) {
    u32 mid=flash_read_mid();
    ts2_log("FLASH MID=");
    bench_hex(mid,6);
    if (mid!=0x1360c8u) {
        ts2_log(" SKIP MID\r\n");
        return;
    }
    /* Reject a stuck read bus before interpreting uniform sector reads. */
    u8 tag[4];
    flash_read_page(8,sizeof(tag),tag);
    if (tag[0]!='K' || tag[1]!='N' || tag[2]!='L' || tag[3]!='T') {
        ts2_log(" SKIP HEADER\r\n");
        return;
    }
    ts2_log(" KNLT OK\r\nSDK MAC 76000=");
    ts2_log(bench_sector(0x76000u));
    ts2_log("\r\nSDK CFG 77000=");
    ts2_log(bench_sector(0x77000u));
    ts2_log("\r\n");
}

static u8 bench_inputs(void) {
    return (!!gpio_read(TS2_RELAY_Q2)) | ((!!gpio_read(TS2_RELAY_Q6))<<1);
}

/* Latch even a single sampled high. Limit UART traffic if a pin oscillates. */
static u8 seen_high;
static void bench_watch(u32 now,u8 first) {
    static u8 last, reported_high;
    static u32 report_time;
    u8 pins=bench_inputs();
    seen_high|=pins;
    if (!first && ((pins==last && seen_high==reported_high) ||
                   now-report_time<250u*TS2_MS)) return;
    report_time=now;
    last=pins;
    reported_high=seen_high;
#ifdef TS2_GPIO_PROBE
    ts2_log(pins&1 ? "READ PC4=1" : "READ PC4=0");
#else
    ts2_log(pins&1 ? "IN PC4=1" : "IN PC4=0");
#endif
    ts2_log(pins&2 ? " PC0=1" : " PC0=0");
    ts2_log(" HIGH_SEEN=");
    bench_hex(seen_high,1);
    ts2_log("\r\n");
}
