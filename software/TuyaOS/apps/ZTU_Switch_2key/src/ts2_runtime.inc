/* TS2 runtime shared with simulated host tests. */
#define TS2_MS CLOCK_16M_SYS_TIMER_CLK_1MS
#include "ts2_keys.h"
#include "ts2_settings.h"
#include "ts2_feedback.h"
static ts2_key_t keys[2];
static u8 feedback[2], reset_pending;
static u32 feedback_start[2];
void ts2_network_reset(void);
static u8 startup[2], accepted_startup[2], gesture[2];
static ts2_record_t persisted;
static u32 changed_at;
static u8 dirty;
static void ts2_changed(void) {
    dirty = 1;
    changed_at = clock_time();
}
static void ts2_load(void) {
    if (nv_flashReadNew(1, NV_MODULE_APP, NV_ITEM_TS2, sizeof(persisted), (u8*)&persisted) != NV_SUCC
            || !ts2_valid(&persisted)) {
        ts2_pack(&persisted, channels, startup);
        return;
    }
    /* Restore after zcl_register to apply startup toggle exactly once. */
    for (unsigned i=0;i<2;++i) {
        const ts2_saved_channel_t *s = &persisted.ch[i];
        requested_mode[i] = s->detached;
        accepted_startup[i] = startup[i] = s->startup;
        ts2_restore(&channels[i],s);
        if (startup[i] == 2) ts2_changed();
    }
}
static void ts2_save_due(void) {
    if (!dirty || clock_time() - changed_at < 2000u*TS2_MS) return;
    ts2_record_t next;
    ts2_pack(&next,channels,startup);
    if (!memcmp(&next,&persisted,sizeof(next))) { dirty=0; return; }
    if (nv_flashWriteNew(1,NV_MODULE_APP,NV_ITEM_TS2,sizeof(next),(u8*)&next) == NV_SUCC) {
        persisted=next;
        dirty=0;
    } else changed_at=clock_time();
}
void ts2_sync_modes(void) {
    for (unsigned i=0;i<2;++i) {
        if (!ts2_start_valid(startup[i])) startup[i]=accepted_startup[i];
        if (startup[i]!=accepted_startup[i]) {
            accepted_startup[i]=startup[i];
            ts2_changed();
        }
        if (requested_mode[i]>1) requested_mode[i]=channels[i].detached;
        if (requested_mode[i]!=channels[i].detached) {
            ts2_mode(&channels[i],requested_mode[i]);
            keys[i].clicks=0;
            if (keys[i].stable) {
                keys[i].blocked=1;
                keys[i].hold=0;
                feedback[i]=0;
            }
            ts2_changed();
            app_forcedReport(i+1,ZCL_CLUSTER_GEN_ON_OFF,0xF100);
        }
    }
}
static void ts2_dispatch(u8 ep,u8 cmd) {
    int action = ts2_command(channels, ep, cmd);
    wrk_rpt.extraSend = 1;
    if (startup[ep-1]>=2) ts2_changed();
    if (action >= 0 && zb_isDeviceJoinedNwk()) {
        epInfo_t dst;
        TL_SETSTRUCTCONTENT(dst, 0);
        dst.profileId = HA_PROFILE_ID;
        dst.dstAddrMode = APS_DSTADDR_EP_NOTPRESETNT;
        if (action) zcl_onOff_onCmd(ep + 2, &dst, FALSE);
        else zcl_onOff_offCmd(ep + 2, &dst, FALSE);
    }
}
#ifdef TS2
#include "ts2_io.h"
#else
static u8 ts2_sim_keys;
#endif
void ts2_service(void) {
    ts2_sync_modes();
    u32 now=clock_time();
#ifdef TS2
    u8 mask=ts2_read_keys();
#else
    u8 mask=ts2_sim_keys;
#endif
    for (unsigned i=0;i<2;++i) {
        u8 before=keys[i].hold;
        u8 was_down=keys[i].stable;
        u8 event=ts2_key_poll(&keys[i],now,(mask>>i)&1,channels[i].detached);
        if (keys[i].hold && keys[i].hold!=before) {
            feedback[i]=keys[i].hold;
            feedback_start[i]=now;
        }
        /* Release a 10 s hold once. Never send this as a gesture or mode change. */
        if (was_down && !keys[i].stable && keys[i].hold==10) reset_pending=1;
        if (!event) continue;
#ifdef TS2
        ts2_trace(i,event);
#endif
        if (event==TS2_MODE) {
            requested_mode[i]=!channels[i].detached;
            ts2_sync_modes();
            continue;
        }
        if (event==TS2_SINGLE) ts2_dispatch(i+1,ZCL_CMD_ONOFF_TOGGLE);
        gesture[i]=event;
        app_forcedReport(i+1,ZCL_CLUSTER_GEN_ON_OFF,0xF103);
    }
    u8 red[2];
    for (unsigned i=0;i<2;++i)
        red[i]=ts2_red(&feedback[i],feedback_start[i],now,channels[i].on);
#ifdef TS2
    ts2_lights(red[0],red[1],!channels[0].on && !channels[1].on);
    ts2_flush();
#else
    (void)red;
#endif
    ts2_save_due();
    if (reset_pending && feedback[0]!=10 && feedback[1]!=10) {
        reset_pending=0;
        ts2_network_reset();
    }
}
