#include <switch.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include "btstack_memory.h"
#include "btstack_event.h"
#include "hci.h"
#include "hci_dump.h"
#include "btstack_run_loop_embedded.h"
#include "btstack_chipset_bcm.h"
#include "btstack_tlv_posix.h"
#include "classic/btstack_link_key_db_tlv.h"
#include "btstack_hid.h"
#include "controller_state.h"
#include "nx_bt.h"
#include "references.h"
#include "controller_ui.h"
#include "input_gate.h"
#include "input_bus.h"
#include "nfc_access.h"
#include "nfc_dumper.h"
#include "app_updater.h"
extern uint8_t port_identity[6];
extern atomic_bool port_connected;
void port_hid_shutdown(void);
static atomic_bool ready,quit,worker_done;
static atomic_uint_fast64_t capture_until_ms;
static bool home_blocked,hidsys_open,home_active,capture_active,capture_routed,lbl_open,psm_open;
static atomic_uint battery_byte_atomic;
static HidSixAxisSensorHandle sa_handheld,sa_fullkey,sa_joydual[2];
static bool sa_handheld_ok,sa_fullkey_ok,sa_joydual_ok;
static Mutex protocol_mutex,log_mutex;
void nfc_access_lock(void){mutexLock(&protocol_mutex);}
void nfc_access_unlock(void){mutexUnlock(&protocol_mutex);}
static PadState pad;
static btstack_packet_callback_registration_t observer;
static btstack_tlv_posix_t tlv_context;
void app_log(const char *fmt, ...) {
    char buf[384]; va_list args; va_start(args,fmt); vsnprintf(buf,sizeof(buf),fmt,args); va_end(args);
    mutexLock(&log_mutex);
    FILE *f=fopen("sdmc:/switch/amiipad/amiipad.log","a");
    if(f) {fprintf(f,"%s\n",buf);fclose(f);}
    mutexUnlock(&log_mutex);
}
static void dump_message(int level,const char *fmt,va_list args) {
    if(level!=HCI_DUMP_LOG_LEVEL_ERROR) return;
    char buf[300]; vsnprintf(buf,sizeof(buf),fmt,args); app_log("BTstack: %s",buf);
}
static void dump_packet(uint8_t type,uint8_t in,uint8_t *p,uint16_t n) {
    (void)type;(void)in;(void)p;(void)n;
    // No raw HCI dump: pairing events can carry link keys.
}
static void pack_stick(uint8_t *b,HidAnalogStickState s) {
    int x=2048+(int64_t)s.x*1792/32768, y=2048+(int64_t)s.y*1792/32768;
    b[0]=x;b[1]=((x>>8)&15)|((y&15)<<4);b[2]=y>>4;
}
static int16_t clamp_i16(float v) {
    if (v > 32767.0f) return 32767;
    if (v < -32768.0f) return -32768;
    return (int16_t)v;
}

static uint64_t now_ms(void){return armTicksToNs(armGetSystemTick())/1000000ULL;}
/* While Capture is routed to the app, HOS reports a short press only as an applet message; it becomes a Capture pulse
 * for the remote console. HOME and long Capture never reach the app, so the Play screen offers touch buttons for them. */
static bool amiipad_main_loop(void) {
    u32 msg=0;
    if(R_FAILED(appletGetMessage(&msg)))return true;
    if(msg==AppletMessage_CaptureButtonShortPressed) {
        atomic_store(&capture_until_ms,now_ms()+120);
        return true;
    }

    return appletProcessMessage(msg);
}
static bool read_active_sixaxis(HidSixAxisSensorState *out) {
    u32 style = padGetStyleSet(&pad);
    /* Handheld first: a virtual or idle Pro Controller on No1 must not shadow the console's own IMU */
    if ((style & HidNpadStyleTag_NpadHandheld) && sa_handheld_ok && hidGetSixAxisSensorStates(sa_handheld, out, 1) > 0)
        return true;
    if ((style & HidNpadStyleTag_NpadFullKey) && sa_fullkey_ok && hidGetSixAxisSensorStates(sa_fullkey, out, 1) > 0)
        return true;
    if ((style & HidNpadStyleTag_NpadJoyDual) && sa_joydual_ok) {
        /* Prefer right Joy-Con (index 1) where gyro aiming normally lives; fall back to left */
        if (hidGetSixAxisSensorStates(sa_joydual[1], out, 1) > 0) return true;
        if (hidGetSixAxisSensorStates(sa_joydual[0], out, 1) > 0) return true;
    }
    if (sa_handheld_ok && hidGetSixAxisSensorStates(sa_handheld, out, 1) > 0)
        return true;
    return false;
}

static void update_input(void) {
    padUpdate(&pad);u64 raw_k=padGetButtons(&pad),k=raw_k;uint8_t b[3]={0},s[6];
    HidTouchScreenState touch={0};hidGetTouchScreenStates(&touch,1);
    static int tx,ty;
    if(touch.count){tx=touch.touches[0].x;ty=touch.touches[0].y;}
    float gx=0.0f,gy=0.0f;
    HidSixAxisSensorState sa={0};
    bool have_sa=read_active_sixaxis(&sa);
    if(have_sa) {
        static int cal_samples;
        static float base_x,base_y;
        float ax=sa.acceleration.x,ay=sa.acceleration.y;
        if(cal_samples<10) {
            base_x=(base_x*cal_samples+ax)/(cal_samples+1);
            base_y=(base_y*cal_samples+ay)/(cal_samples+1);
            cal_samples++;
        } else {
            base_x+=(ax-base_x)*0.00025f;
            base_y+=(ay-base_y)*0.00025f;
        }
        gx=(ax-base_x)*2.4f + sa.angular_velocity.y*0.22f;
        gy=-(ay-base_y)*2.4f + sa.angular_velocity.x*0.22f;
        if(gx<-1.0f)gx=-1.0f;else if(gx>1.0f)gx=1.0f;
        if(gy<-1.0f)gy=-1.0f;else if(gy>1.0f)gy=1.0f;
    }
    static InputGate gate={.waiting_for_release=true};
    HidAnalogStickState left=padGetStickPos(&pad,0),right=padGetStickPos(&pad,1);
    input_bus_publish((UiInput){.down=padGetButtonsDown(&pad),.held=raw_k,
        .lx=left.x,.ly=left.y,.rx=right.x,.ry=right.y,.tx=tx,.ty=ty,.touched=touch.count!=0,
        .gx=gx,.gy=gy});
    static uint64_t exit_held;
    if((raw_k&(HidNpadButton_Plus|HidNpadButton_Minus))==(HidNpadButton_Plus|HidNpadButton_Minus)) {
        if(!exit_held)exit_held=armGetSystemTick();
        if(armTicksToNs(armGetSystemTick()-exit_held)>2000000000ULL)quit=true;
    } else exit_held=0;
    bool blocked=input_gate_block(&gate,input_bus_menu(),raw_k,left.x,left.y,right.x,right.y);
    if(blocked)k=0;
    if(k&HidNpadButton_Y)b[0]|=1;
    if(k&HidNpadButton_X)b[0]|=2;
    if(k&HidNpadButton_B)b[0]|=4;
    if(k&HidNpadButton_A)b[0]|=8;
    if(k&HidNpadButton_R)b[0]|=0x40;
    if(k&HidNpadButton_ZR)b[0]|=0x80;
    if(k&HidNpadButton_Minus)b[1]|=1;
    if(k&HidNpadButton_Plus)b[1]|=2;
    if(k&HidNpadButton_StickR)b[1]|=4;
    if(k&HidNpadButton_StickL)b[1]|=8;
    if(k&HidNpadButton_Down)b[2]|=1;
    if(k&HidNpadButton_Up)b[2]|=2;
    if(k&HidNpadButton_Right)b[2]|=4;
    if(k&HidNpadButton_Left)b[2]|=8;
    if(k&HidNpadButton_L)b[2]|=0x40;
    if(k&HidNpadButton_ZL)b[2]|=0x80;
    /* Play mode: HOME from the touch button (held while touched), Capture from the short-press message or the Video button */
    uint64_t pulse_now=now_ms();
    if(!blocked && controller_ui_home_held())b[1]|=0x10;
    if(!blocked && pulse_now<atomic_load(&capture_until_ms))b[1]|=0x20;
    HidAnalogStickState zero={0};
    pack_stick(s,blocked?zero:left);
    pack_stick(s+3,blocked?zero:right);
    controller_state_t *state=controller_state_get();
    state->right_buttons=b[0];state->shared_buttons=b[1];state->left_buttons=b[2];
    state->battery_byte=(uint8_t)atomic_load(&battery_byte_atomic);
    state->left_stick_x=s[0]|((s[1]&15)<<8);state->left_stick_y=(s[1]>>4)|(s[2]<<4);
    state->right_stick_x=s[3]|((s[4]&15)<<8);state->right_stick_y=(s[4]>>4)|(s[5]<<4);
    if(!blocked && have_sa) {
        /* Translate Switch Handheld/Joy-Con SixAxis to Switch Pro Controller IMU frame */
        /* npad frame (x right, y forward, z up; accel = gravity vector) to Pro Controller sensor frame
         * (x forward, y left, z up; accel = reaction force), derived from SDL_hidapi_switch.c SendSensorUpdate.
         * Scale matches the factory calibration in SPI: 4096 LSB per G, 936/13371 dps per LSB (1.0 = one turn per second). */
        state->accel_x=clamp_i16(-sa.acceleration.y * 4096.0f);
        state->accel_y=clamp_i16(sa.acceleration.x * 4096.0f);
        state->accel_z=clamp_i16(-sa.acceleration.z * 4096.0f);
        state->gyro_x=clamp_i16(sa.angular_velocity.y * 5143.0f);
        state->gyro_y=clamp_i16(-sa.angular_velocity.x * 5143.0f);
        state->gyro_z=clamp_i16(sa.angular_velocity.z * 5143.0f);
        state->imu_valid=true;
    } else {
        state->imu_valid=false;
    }
}

static void observe_hci(uint8_t type,uint16_t channel,uint8_t *p,uint16_t n) {
    (void)channel;
    if(type!=HCI_EVENT_PACKET || n<2)return;
    switch(p[0]) {
        case BTSTACK_EVENT_STATE:
            app_log("BTstack state=%u",btstack_event_state_get_state(p));
            if(btstack_event_state_get_state(p)==HCI_STATE_WORKING) {
                ready=true;app_log("READY: Pro Controller (JereDev port)");
            }
            break;
        case HCI_EVENT_DISCONNECTION_COMPLETE:
            if(n>=6)app_log("ACL disconnect reason=%02X",p[5]);
            break;
        case HCI_EVENT_COMMAND_COMPLETE:
            if(n>=6 && p[5])app_log("HCI command %02X%02X status=%02X",p[4],p[3],p[5]);
            break;
    }
}
static void bluetooth_worker(void *arg) {
    (void)arg;
    bool acquired=nx_bt_acquire();
    if(acquired) {
        btstack_memory_init();btstack_run_loop_init(btstack_run_loop_embedded_get_instance());
        static const hci_dump_t dump={.log_packet=dump_packet,.log_message=dump_message};
        hci_dump_init(&dump);hci_dump_enable_packet_log(false);
        hci_init(nx_bt_transport(),nx_bt_config());hci_set_chipset(btstack_chipset_bcm_instance());
        // Private application identity/bonds; never access Horizon's Bluetooth database.
        FILE *f=fopen("sdmc:/switch/amiipad/address.bin","rb");
        bool have_identity=f && fread(port_identity,1,6,f)==6;if(f)fclose(f);
        if(!have_identity) {
            randomGet(port_identity,6);port_identity[0]=0x02;
            f=fopen("sdmc:/switch/amiipad/address.bin","wb");if(f){fwrite(port_identity,1,6,f);fclose(f);}
        }
        hci_set_bd_addr(port_identity);
        const btstack_tlv_t *tlv=btstack_tlv_posix_init_instance(&tlv_context,"sdmc:/switch/amiipad/bonds.tlv");
        hci_set_link_key_db(btstack_link_key_db_tlv_get_instance(tlv,&tlv_context));
        observer.callback=observe_hci;hci_add_event_handler(&observer);
        nfc_access_lock();btstack_hid_init();nfc_access_unlock();
        uint64_t start=armGetSystemTick(),last_stop_check=start;
        while(!quit && !nx_bt_failed()) {
            update_input();
            nfc_access_lock();nx_bt_poll();btstack_run_loop_embedded_execute_once();nfc_access_unlock();
            uint64_t now=armGetSystemTick();
            if(armTicksToNs(now-last_stop_check)>500000000ULL) {
                FILE *stop_file=fopen("sdmc:/switch/amiipad/stop","rb");
                if(stop_file){fclose(stop_file);remove("sdmc:/switch/amiipad/stop");quit=true;}
                last_stop_check=now;
            }
            if(!ready && armTicksToNs(now-start)>60000000000ULL){app_log("Initialization timed out");break;}
            svcSleepThread(1000000);
        }
        nfc_access_lock();port_hid_shutdown();hci_power_control(HCI_POWER_OFF);nfc_access_unlock();
        uint64_t stop=armGetSystemTick();
        while(hci_get_state()!=HCI_STATE_OFF && !nx_bt_failed() && armTicksToNs(armGetSystemTick()-stop)<3000000000ULL) {
            nfc_access_lock();nx_bt_poll();btstack_run_loop_embedded_execute_once();nfc_access_unlock();
            svcSleepThread(1000000);
        }
        hci_close();btstack_tlv_posix_deinit(&tlv_context);
    }
    nx_bt_release();worker_done=true;
}
int main(int argc,char **argv) {
    (void)argc;(void)argv;
    mutexInit(&protocol_mutex);
    mutexInit(&log_mutex);
    if(R_FAILED(romfsInit()))return 1;
    if(!controller_ui_init()){controller_ui_exit();romfsExit();return 1;}
    mkdir("sdmc:/switch/amiipad", 0777);
    mkdir("sdmc:/switch/amiipad/amiibo", 0777);
    mkdir("sdmc:/switch/amiipad/cache", 0777);
    mkdir("sdmc:/switch/amiipad/cache/amiibo", 0777);
    mkdir("sdmc:/switch/amiipad/cache/games", 0777);
    FILE *init_log=fopen("sdmc:/switch/amiipad/amiipad.log","w");if(init_log)fclose(init_log);
    app_log("Amiipad v" APP_VERSION_STR " - Universal Switch Pro + NFC + IMU");
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);hidInitializeTouchScreen();
    /* Open SixAxis sensors for Handheld (Lite/v1/v2/OLED), Pro Controller, and detached Dual Joy-Con */
    if(R_SUCCEEDED(hidGetSixAxisSensorHandles(&sa_handheld,1,HidNpadIdType_Handheld,HidNpadStyleTag_NpadHandheld)))
        sa_handheld_ok=R_SUCCEEDED(hidStartSixAxisSensor(sa_handheld));
    if(R_SUCCEEDED(hidGetSixAxisSensorHandles(&sa_fullkey,1,HidNpadIdType_No1,HidNpadStyleTag_NpadFullKey)))
        sa_fullkey_ok=R_SUCCEEDED(hidStartSixAxisSensor(sa_fullkey));
    if(R_SUCCEEDED(hidGetSixAxisSensorHandles(sa_joydual,2,HidNpadIdType_No1,HidNpadStyleTag_NpadJoyDual)))
        sa_joydual_ok=R_SUCCEEDED(hidStartSixAxisSensor(sa_joydual[0])) || R_SUCCEEDED(hidStartSixAxisSensor(sa_joydual[1]));
    app_log("SixAxis sensors: handheld=%d fullkey=%d joydual=%d",sa_handheld_ok,sa_fullkey_ok,sa_joydual_ok);
    lbl_open=R_SUCCEEDED(lblInitialize());
    psm_open=R_SUCCEEDED(psmInitialize());
    atomic_store(&battery_byte_atomic,0x8E);
    bool sock_open=R_SUCCEEDED(socketInitializeDefault());
    if(sock_open)app_updater_start();
    nfc_dumper_start();
    controller_state_init(controller_state_get());
    hidsys_open=R_SUCCEEDED(hidsysInitialize());
    if(hidsys_open) {
        Result rc=hidsysActivateHomeButton();app_log("Activate HOME: %08X",rc);home_active=R_SUCCEEDED(rc);
        capture_active=R_SUCCEEDED(hidsysActivateCaptureButton());
    }
    /* Never intercept HOME or Capture while in Menu mode; dynamically intercept ONLY in Play mode! */
    home_blocked=false;capture_routed=false;
    controller_ui_draw(false,false);
    appletSetAutoSleepDisabled(true);appletLockExit();appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend);remove("sdmc:/switch/amiipad/stop");
    Thread worker;
    Result rc=threadCreate(&worker,bluetooth_worker,NULL,NULL,128*1024,0x2b,1);
    bool created=R_SUCCEEDED(rc),started=false;
    if(created){rc=threadStart(&worker);started=R_SUCCEEDED(rc);}
    bool backlight_off=false;
    if(started) {
        while(amiipad_main_loop() && !worker_done && !quit) {
            UiInput input=input_bus_take();
            controller_ui_axes(input.lx,input.ly,input.rx,input.ry);
            controller_ui_gyro(input.gx,input.gy);
            controller_ui_touch_edges(input.touch_down,input.down_x,input.down_y,input.touch_up,input.up_x,input.up_y);
            controller_ui_input(input.down,input.tx,input.ty,input.touched);
            if(controller_ui_take_video())atomic_store(&capture_until_ms,now_ms()+1500);
            nfc_dumper_set_enabled(ready);
            bool want_play = !input_bus_menu();
            if(home_active && want_play!=home_blocked) {
                if(want_play) home_blocked=R_SUCCEEDED(appletBeginBlockingHomeButtonShortAndLongPressed(0));
                else { appletEndBlockingHomeButtonShortAndLongPressed(); home_blocked=false; }
            }
            if(capture_active && want_play!=capture_routed) {
                if(want_play) capture_routed=R_SUCCEEDED(appletSetRequiresCaptureButtonShortPressedMessage(true));
                else { appletSetRequiresCaptureButtonShortPressedMessage(false); capture_routed=false; }
            }
            static uint64_t last_bat_tick;
            uint64_t now_tick=armGetSystemTick();
            if(psm_open && (!last_bat_tick || armTicksToNs(now_tick-last_bat_tick)>5000000000ULL)) {
                u32 pct=100; PsmChargerType chg=PsmChargerType_Unconnected;
                if(R_SUCCEEDED(psmGetBatteryChargePercentage(&pct))) {
                    psmGetChargerType(&chg);
                    uint8_t lvl = pct>=80?8 : pct>=50?6 : pct>=25?4 : pct>=10?2 : 0;
                    if(chg!=PsmChargerType_Unconnected) lvl |= 1;
                    atomic_store(&battery_byte_atomic, (uint8_t)((lvl<<4)|0x0E));
                }
                last_bat_tick=now_tick;
            }
            bool want_off=controller_ui_screen_off();
            if(want_off!=backlight_off) {
                backlight_off=want_off;
                if(lbl_open) {
                    if(backlight_off)lblSwitchBacklightOff(0);
                    else lblSwitchBacklightOn(0);
                }
            }
            if(controller_ui_quit())quit=true;
            controller_ui_draw(port_connected,ready);
            svcSleepThread(backlight_off?16000000:1000000);
        }
        quit=true;threadWaitForExit(&worker);
    } else app_log("Bluetooth thread: %08X",rc);
    nfc_dumper_stop();
    if(sock_open){app_updater_stop();socketExit();}
    if(psm_open)psmExit();
    if(lbl_open){if(backlight_off)lblSwitchBacklightOn(0);lblExit();}
    if(sa_handheld_ok)hidStopSixAxisSensor(sa_handheld);
    if(sa_fullkey_ok)hidStopSixAxisSensor(sa_fullkey);
    if(sa_joydual_ok){hidStopSixAxisSensor(sa_joydual[0]);hidStopSixAxisSensor(sa_joydual[1]);}
    if(created)threadClose(&worker);
    if(capture_routed)appletSetRequiresCaptureButtonShortPressedMessage(false);
    if(home_blocked)appletEndBlockingHomeButtonShortAndLongPressed();
    if(hidsys_open)hidsysExit();
    appletSetAutoSleepDisabled(false);app_log("Bluetooth restored.");
    controller_ui_exit();romfsExit();app_updater_finish();appletUnlockExit();return 0;
}
