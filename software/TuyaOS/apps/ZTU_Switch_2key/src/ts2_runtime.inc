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
static ts2_led_config_t led_cfg=TS2_LED_DEFAULT, led_request=TS2_LED_DEFAULT;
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
        ts2_pack(&persisted, channels, startup, &led_cfg);
        return;
    }
    ts2_led_config_t restored=TS2_LED_DEFAULT;
    if (persisted.version==2) {
        for (unsigned i=0;i<2;++i) restored.red[i]=(persisted.ch[i].last>>1)&3;
        restored.blue=(persisted.ch[0].last>>3)&1;
    }
    led_request=led_cfg=restored;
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
    ts2_pack(&next,channels,startup,&led_cfg);
    if (!memcmp(&next,&persisted,sizeof(next))) { dirty=0; return; }
    if (nv_flashWriteNew(1,NV_MODULE_APP,NV_ITEM_TS2,sizeof(next),(u8*)&next) == NV_SUCC) {
        persisted=next;
        dirty=0;
    } else changed_at=clock_time();
}
static void ts2_sync_led(u8 *value,u8 *request,u8 max,u8 ep,unsigned attr) {
    if (*request>max) *request=*value;
    if (*request==*value) return;
    *value=*request;
    ts2_changed();
    app_forcedReport(ep,ZCL_CLUSTER_GEN_ON_OFF,attr);
}
void ts2_sync_modes(void) {
    ts2_sync_led(&led_cfg.blue,&led_request.blue,1,1,0xF104);
    for (unsigned i=0;i<2;++i) {
        ts2_sync_led(&led_cfg.red[i],&led_request.red[i],TS2_LED_INVERTED,i+1,0xF101);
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
static void ts2_apply_outputs(void) {
    static u8 previous=0xff;
    u8 mask=channels[0].relay | (channels[1].relay<<1);
    if (mask==previous) return;
    gpio_write(TS2_RELAY_Q2,channels[0].relay);
    gpio_write(TS2_RELAY_Q6,channels[1].relay);
    previous=mask;
    ts2_log(mask&1 ? "OUT PC4=1" : "OUT PC4=0");
    ts2_log(mask&2 ? " PC0=1\r\n" : " PC0=0\r\n");
}
#else
static u8 ts2_sim_keys;
#endif
void ts2_service(void) {
    ts2_sync_modes();
    u32 now=clock_time();
#ifdef TS2
    static u8 previous_join=0xff;
    u8 joined=!!zb_isDeviceJoinedNwk();
    if (joined!=previous_join) {
        ts2_log(joined ? "NET JOINED\r\n" : "NET OFFLINE\r\n");
        previous_join=joined;
    }
    u8 mask=ts2_read_keys();
#else
    u8 mask=ts2_sim_keys;
#endif
    for (unsigned i=0;i<2;++i) {
        u8 before=keys[i].hold;
        u8 event=ts2_key_poll(&keys[i],now,(mask>>i)&1,channels[i].detached);
        if (keys[i].hold && keys[i].hold!=before) {
            feedback[i]=keys[i].hold;
            feedback_start[i]=ts2_signal_start(keys[i].down,keys[i].hold);
        }
        /* Release a 10 s hold once. Never send this as a gesture or mode change. */
        if (!event) continue;
#ifdef TS2
        ts2_trace(i,event);
#endif
        if (event==TS2_RESET) { reset_pending=1; continue; }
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
        red[i]=ts2_red(&feedback[i],feedback_start[i],now,ts2_indicator(led_cfg.red[i],channels[i].on));
#ifdef TS2
    ts2_apply_outputs();
    ts2_lights(red[0],red[1],ts2_blue(led_cfg.blue,channels[0].on,channels[1].on));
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
