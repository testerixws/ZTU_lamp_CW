/* Compile the application runtime with in-memory NV, simulated ticks and Zigbee. */
#include "ts2_logic.h"
typedef unsigned char u8;
typedef unsigned int u32;
#define CLOCK_16M_SYS_TIMER_CLK_1MS 16000u
#define NV_SUCC 0
#define ZCL_CMD_ONOFF_TOGGLE 2
#define TL_SETSTRUCTCONTENT(p,a) ((p)=(epInfo_t){0})
#define HA_PROFILE_ID 260
#define APS_DSTADDR_EP_NOTPRESETNT 0
#define FALSE 0
#define ZCL_CLUSTER_GEN_ON_OFF 6
typedef struct {int profileId, dstAddrMode;} epInfo_t;
static ts2_channel_t channels[2];
static u8 requested_mode[2], flash[8];
static struct {u8 extraSend;} wrk_rpt;
static unsigned ticks, writes, fail, sends, last_ep, last_cmd, events[2], last_event[2];
static unsigned clock_time(void) {return ticks;}
static int zb_isDeviceJoinedNwk(void) {return 1;}
static void sent(u8 ep,u8 cmd){++sends; last_ep=ep; last_cmd=cmd;}
#define zcl_onOff_onCmd(ep,dst,f) ((void)(dst),sent(ep,1))
#define zcl_onOff_offCmd(ep,dst,f) ((void)(dst),sent(ep,0))
static void app_forcedReport(u8 ep,int cluster,int attr);
static int compare(u8 *a,u8 *b,unsigned n) {
    for(unsigned i=0;i<n;++i) if(a[i]!=b[i]) return 1;
    return 0;
}
#define memcmp(a,b,n) compare((u8*)(a),(u8*)(b),n)
static int transfer(u8 *p,unsigned n,int write){
    if(n!=8) return 1;
    if(write){++writes; if(fail)return 1;}
    for(unsigned i=0;i<n;++i) if(write) flash[i]=p[i]; else p[i]=flash[i];
    return 0;
}
#define nv_flashReadNew(a,b,c,n,p) transfer(p,n,0)
#define nv_flashWriteNew(a,b,c,n,p) transfer(p,n,1)
static unsigned resets;
void ts2_network_reset(void) { ++resets; }
#include "ts2_runtime.inc"
static void app_forcedReport(u8 ep,int cluster,int attr) {
    if(cluster==6 && attr==0xf103) {++events[ep-1]; last_event[ep-1]=gesture[ep-1];}
}
static void step(unsigned ms,u8 mask) {
    ticks+=ms*TS2_MS; ts2_sim_keys=mask; ts2_service();
}
static void edge(u8 mask) {step(20,mask);step(25,mask);}
static void tap(u8 mask) {edge(mask);edge(0);}
#define CHECK(expr) do {if(!(expr))return __LINE__;} while(0)
__declspec(dllexport) int runtime_test(void) {
    /* A second press exactly at the deadline starts a separate click. */
    for (unsigned mode=0;mode<2;++mode) {
        ts2_key_t key={0};
        unsigned limit=(mode ? 350u : 180u)*TS2_MS;
        unsigned base=0xffff0000u;
        key.ready=1;
        key.clicks=1;
        key.up=base;
        CHECK(ts2_key_poll(&key,base+limit-1,0,mode)==TS2_NONE);
        CHECK(ts2_key_poll(&key,base+limit,1,mode)==TS2_SINGLE);
        CHECK(ts2_key_poll(&key,base+limit+25u*TS2_MS,1,mode)==TS2_NONE && key.stable);
    }
    ts2_load();
    CHECK(!dirty && !channels[0].on && !channels[1].on);
    step(0,1);step(6000,1);edge(0);
    CHECK(!channels[0].detached && !events[0]);
    step(2,1);step(10,0);step(25,0);
    CHECK(!events[0]);
    tap(1);tap(1);step(350,0);
    CHECK(!events[0] && !channels[0].on);
    tap(2);tap(2);tap(2);step(350,0);
    CHECK(!events[1] && !channels[1].on);
    /* tap ends 25 ms after release, next edge starts 20 ms later. */
    tap(1);step(134,0);tap(1);step(304,0);tap(1);step(350,0);
    CHECK(!events[0] && !channels[0].on); /* 179 ms then 349 ms */
    tap(3);step(154,0);
    CHECK(!events[0] && !events[1]);
    step(1,0);
    CHECK(events[0]==1 && events[1]==1 && channels[0].on && channels[1].on && !sends);
    edge(1);step(4954,1);edge(0); /* 4999 ms */
    CHECK(!channels[0].detached);
    edge(1);step(4955,1);edge(0); /* 5000 ms */
    CHECK(channels[0].detached && !channels[1].detached);
    tap(1);step(320,0);
    CHECK(sends==0);
    ts2_dispatch(1,0); /* HA update during the click gap */
    step(10,0);
    CHECK(sends==2 && last_ep==3 && last_cmd==1 && last_event[0]==TS2_SINGLE);
    tap(1);tap(1);step(350,0);
    CHECK(last_event[0]==TS2_DOUBLE && sends==2);
    tap(1);tap(1);tap(1);
    step(324,0);
    CHECK(events[0]==3 && last_event[0]==TS2_DOUBLE);
    step(1,0);
    CHECK(events[0]==4 && last_event[0]==TS2_TRIPLE && sends==2);
    const unsigned bursts[]={4,5,6,9,260};
    for (unsigned b=0;b<sizeof(bursts)/sizeof(bursts[0]);++b) {
        for (unsigned j=0;j<bursts[b];++j) tap(1);
        step(350,0);
        CHECK(events[0]==4 && sends==2 && channels[0].on);
    }
    edge(1);step(700,1);edge(0);
    CHECK(last_event[0]==TS2_LONG && sends==2);
    edge(1);step(5070,1);
    CHECK(feedback[0]==5 && !resets);
    step(5030,1);
    CHECK(feedback[0]==10 && !resets);
    edge(0);
    CHECK(reset_pending && !resets);
    step(1800,0);step(2000,0);
    CHECK(resets==1 && !reset_pending && sends==2);
    CHECK(channels[0].detached && events[0]==5);
    requested_mode[1]=1;step(0,0);
    ticks=0xffff0000u;
    tap(3);step(351,0);
    CHECK(sends==4 && last_ep==4 && last_cmd==0 && !channels[0].on && !channels[1].on);
    tap(1);requested_mode[0]=0;step(400,0);
    CHECK(!channels[0].on && !channels[0].relay && sends==4);
    startup[0]=255;startup[1]=2;step(0,0);
    ts2_dispatch(1,1);
    unsigned n=writes;
    step(1999,0);CHECK(writes==n);
    fail=1;step(1,0);CHECK(writes==n+1 && dirty);
    fail=0;step(2000,0);CHECK(writes==n+2 && !dirty);
    ts2_dispatch(1,0);ts2_dispatch(1,1);step(2000,0);
    CHECK(writes==n+2);
    channels[0].on=0;
    ts2_load();
    CHECK(channels[0].on && channels[1].on && channels[1].detached && dirty);
    step(2000,0);ts2_load();CHECK(!channels[1].on && channels[1].relay);
    ts2_record_t rec=persisted;
    CHECK(ts2_valid(&rec));
    for(unsigned i=0;i<64;i++){
        rec=persisted; ((u8*)&rec)[i/8]^=1u<<(i%8);
        CHECK(!ts2_valid(&rec));
    }
    rec=persisted;rec.version=2;rec.crc=ts2_crc(&rec);CHECK(!ts2_valid(&rec));
    rec=persisted;rec.ch[0].startup=3;rec.crc=ts2_crc(&rec);CHECK(!ts2_valid(&rec));
    return 0;
}
