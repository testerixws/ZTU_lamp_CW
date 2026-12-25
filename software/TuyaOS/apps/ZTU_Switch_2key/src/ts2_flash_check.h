#pragma once
/* Uniform-sector detection is not a calibration validity check. */
static u8 ts2_sector_kind(u32 base) {
    u8 page[64], all_zero=1, all_ff=1;
    for (unsigned off=0;off<4096;off+=sizeof(page)) {
        flash_read_page(base+off,sizeof(page),page);
        for (unsigned j=0;j<sizeof(page);++j) {
            if (page[j]) all_zero=0;
            if (page[j]!=0xff) all_ff=0;
        }
    }
    return all_zero ? 0 : all_ff ? 1 : 2;
}

#ifndef TS2_BENCH
static const char *ts2_flash_blocker(void) {
    if (flash_read_mid()!=0x1360c8u) return "MID";
    u8 mac[8];
    flash_read_page(0x76000u,8,mac);
    if (mac[3]!=0x38 || mac[4]!=0xc1 || mac[5]!=0xa4) return "MAC";
    if (ts2_sector_kind(0x77000u)!=2) return "CFG";
    return 0;
}
#endif
