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
#include "deck.h"
#include "guitar_bonds.h"
static Surface view;
static Mutex view_lock,log_mutex;
static atomic_uint battery_byte_atomic;
static PadState pad;
extern uint8_t port_identity[6];
extern atomic_bool port_connected;
void port_hid_shutdown(void);
static atomic_bool ready,quit,worker_done;
static atomic_uint_fast64_t capture_until_ms;
static btstack_packet_callback_registration_t observer;
static btstack_tlv_posix_t tlv_context;
void app_log(const char *fmt, ...) {
    char buf[384]; va_list args; va_start(args,fmt); vsnprintf(buf,sizeof(buf),fmt,args); va_end(args);
    mutexLock(&log_mutex);
    FILE *f=fopen("sdmc:/switch/riitarrd/riitarrd.log","a");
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
static uint64_t now_ms(void){return armTicksToNs(armGetSystemTick())/1000000ULL;}
/* While Capture is routed to the app, HOS reports a short press only as an applet message; it becomes a Capture pulse
 * for the remote console. HOME and long Capture never reach the app, so the Play screen offers touch buttons for them. */
static bool riitarrd_main_loop(void) {
    u32 msg=0;
    if(R_FAILED(appletGetMessage(&msg)))return true;
    if(msg==AppletMessage_CaptureButtonShortPressed) {
        atomic_store(&capture_until_ms,now_ms()+120);
        return true;
    }

    return appletProcessMessage(msg);
}
static uint16_t axis(int value){return 2048+value*1792/32768;}
static void update_input(void){
    static Gesture fingers;
    static unsigned previous;
    static uint64_t exit_start;
    HidTouchScreenState ts={0};
    Contact contacts[16];
    hidGetTouchScreenStates(&ts,1);
    int count=ts.count>16?16:ts.count;
    for(int i=0;i<count;i++){
        HidTouchState t=ts.touches[i];
        contacts[i]=(Contact){t.finger_id,t.x,t.y};
    }
    static Editor editor;
    static bool wait_release,was_down;
    bool first=count&&!was_down;
    was_down=count>0;
    if(wait_release){
        if(count)return;
        wait_release=false;
    }
    int tx=count?contacts[0].x:0,ty=count?contacts[0].y:0;
    if(first&&!editor.view.open&&tx>=224&&tx<352&&ty>=10&&ty<72){
        int phase=pickup_read().cal;
        if(phase<CAL_WAIT||phase>CAL_CHORD){
            controller_state_init(controller_state_get());
            guitar_link(false);
            settings_begin(&editor);
            fingers=(Gesture){0};previous=0;exit_start=0;
        }
    }
    if(editor.view.open){
        int action=settings_touch(&editor,tx,ty,count>0,(uint32_t)now_ms());
        if(action!=MENU_WAIT){
            if(action==MENU_SAVED){
                guitar_reload();
                pickup_reload(editor.draft.mode);
            }
            guitar_link(port_connected);
            editor.view.open=false;wait_release=true;
        }
        mutexLock(&view_lock);
        view=(Surface){.menu=editor.view};
        mutexUnlock(&view_lock);
        return;
    }
    Surface out=touchscreen(&fingers,contacts,count);
    if((out.local&~previous)&(1u<<SCAN_KEY))guitar_find();
    unsigned tapped=out.local&~previous;
    if(tapped&(1u<<CAL_KEY))pickup_calibrate();
    pickup_controls((tapped>>MIC_KEY)&1,2*((int)((tapped>>HARD_KEY)&1)-(int)((tapped>>SOFT_KEY)&1)));
    out.audio=pickup_read();
    static bool touching_skip;
    bool skip=skip_touch(contacts,count);
    if(skip&&!touching_skip&&out.audio.cal==CAL_CHORD)pickup_skip_chords();
    touching_skip=skip;
    previous=out.local;
    padUpdate(&pad);
    uint64_t k=padGetButtons(&pad);
    HidAnalogStickState l=padGetStickPos(&pad,0),r=padGetStickPos(&pad,1);
    GuitarFrame handheld={.x=l.x,.y=l.y,.rx=r.x,.ry=r.y},guitar={0};
    // libnx Npad A through D-pad Down, least significant bit first.
    static const unsigned map[]={G_A,G_B,G_X,G_Y,G_LS,G_RS,G_L,G_R,
        G_ZL,G_ZR,G_PLUS,G_MINUS,G_LEFT,G_UP,G_RIGHT,G_DOWN};
    for(unsigned i=0;i<16;i++)if(k&(1u<<i))
        handheld.buttons[map[i]/8]|=1u<<(map[i]%8);
    uint64_t ms=now_ms();
    if(ms<atomic_load(&capture_until_ms))handheld.buttons[1]|=0x20;
    if(out.local&(1u<<EXIT_KEY)){
        if(!exit_start)exit_start=ms;
        if(ms-exit_start>=1400)quit=true;
    }else exit_start=0;
    guitar=guitar_output(out.audio.notes.mask,out.audio.notes.strum,
        out.audio.mode>=MIC_JACK&&out.audio.mode<=MIC_USB&&out.audio.channel&&
        !(out.audio.cal>=CAL_WAIT&&out.audio.cal<=CAL_CHORD));
    snprintf(out.pairing,sizeof out.pairing,"%s",guitar_detail());
    out.pad=combine(handheld,guitar,out.pad);
    GuitarFrame a=out.pad;
    controller_state_t *state=controller_state_get();
    state->right_buttons=a.buttons[0];state->shared_buttons=a.buttons[1];state->left_buttons=a.buttons[2];
    state->battery_byte=atomic_load(&battery_byte_atomic);
    state->left_stick_x=axis(a.x);state->left_stick_y=axis(a.y);
    state->right_stick_x=axis(a.rx);state->right_stick_y=axis(a.ry);
    state->imu_valid=false;
    mutexLock(&view_lock);view=out;mutexUnlock(&view_lock);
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
        FILE *f=fopen("sdmc:/switch/riitarrd/address.bin","rb");
        bool have_identity=f && fread(port_identity,1,6,f)==6;if(f)fclose(f);
        if(!have_identity) {
            randomGet(port_identity,6);port_identity[0]=0x02;
            f=fopen("sdmc:/switch/riitarrd/address.bin","wb");if(f){fwrite(port_identity,1,6,f);fclose(f);}
        }
        hci_set_bd_addr(port_identity);
        const btstack_tlv_t *tlv=btstack_tlv_posix_init_instance(&tlv_context,"sdmc:/switch/riitarrd/bonds.tlv");
        hci_set_link_key_db(guitar_bonds(btstack_link_key_db_tlv_get_instance(tlv,&tlv_context)));
        observer.callback=observe_hci;hci_add_event_handler(&observer);
        hci_set_inquiry_mode(INQUIRY_MODE_RSSI_AND_EIR);
        guitar_init();
        btstack_hid_init();
        uint64_t start=armGetSystemTick(),last_stop_check=start;
        while(!quit && !nx_bt_failed()) {
            if(ready)guitar_tick(port_connected);
            update_input();
            nx_bt_poll();btstack_run_loop_embedded_execute_once();
            uint64_t now=armGetSystemTick();
            if(armTicksToNs(now-last_stop_check)>500000000ULL) {
                FILE *stop_file=fopen("sdmc:/switch/riitarrd/stop","rb");
                if(stop_file){fclose(stop_file);remove("sdmc:/switch/riitarrd/stop");quit=true;}
                last_stop_check=now;
            }
            if(!ready && armTicksToNs(now-start)>60000000000ULL){app_log("Initialization timed out");break;}
            svcSleepThread(1000000);
        }
        guitar_stop();port_hid_shutdown();hci_power_control(HCI_POWER_OFF);
        uint64_t stop=armGetSystemTick();
        while(hci_get_state()!=HCI_STATE_OFF && !nx_bt_failed() && armTicksToNs(armGetSystemTick()-stop)<3000000000ULL) {
            nx_bt_poll();btstack_run_loop_embedded_execute_once();
            svcSleepThread(1000000);
        }
        hci_close();btstack_tlv_posix_deinit(&tlv_context);
    }
    nx_bt_release();worker_done=true;
}
int main(int argc,char **argv){
    (void)argc;(void)argv;
    mutexInit(&view_lock);mutexInit(&log_mutex);
    mkdir("sdmc:/switch/riitarrd",0777);
    mkdir("sdmc:/switch/riitarrd",0777);
    rename("sdmc:/switch/riitarrd/riitarrd.log","sdmc:/switch/riitarrd/previous.log");
    FILE *log=fopen("sdmc:/switch/riitarrd/riitarrd.log","w");if(log)fclose(log);
    app_log("riitarrd 1.10.0");
    if(R_FAILED(romfsInit()))return 1;
    bool loaded=deck_load("romfs:/deck.bin","romfs:/states.bin");
    romfsExit();
    if(!loaded){app_log("Missing deck assets");return 1;}
    Framebuffer fb;
    if(R_FAILED(framebufferCreate(&fb,nwindowGetDefault(),1280,720,PIXEL_FORMAT_RGBA_8888,2)))return 1;
    if(R_FAILED(framebufferMakeLinear(&fb))){framebufferClose(&fb);return 1;}
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    controller_state_init(controller_state_get());
    atomic_store(&battery_byte_atomic,0x8e);
    bool psm_open=R_SUCCEEDED(psmInitialize());
    bool capture=R_SUCCEEDED(appletSetRequiresCaptureButtonShortPressedMessage(true));
    appletSetAutoSleepDisabled(true);appletLockExit();
    appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend);
    remove("sdmc:/switch/riitarrd/stop");
    pickup_start();
    Thread worker;
    Result rc=threadCreate(&worker,bluetooth_worker,NULL,NULL,128*1024,0x2b,1);
    bool created=R_SUCCEEDED(rc);
    if(created)rc=threadStart(&worker);
    if(R_SUCCEEDED(rc)){
        uint64_t last=0;
        while(riitarrd_main_loop()&&!worker_done&&!quit){
            if(psm_open&&(!last||now_ms()-last>=5000)){
                u32 pct=100;PsmChargerType chg=PsmChargerType_Unconnected;
                if(R_SUCCEEDED(psmGetBatteryChargePercentage(&pct))){
                    psmGetChargerType(&chg);
                    unsigned level=pct>=80?8:pct>=50?6:pct>=25?4:pct>=10?2:0;
                    if(chg!=PsmChargerType_Unconnected)level|=1;
                    atomic_store(&battery_byte_atomic,(level<<4)|0x0e);
                }
                last=now_ms();
            }
            mutexLock(&view_lock);Surface current=view;mutexUnlock(&view_lock);
            u32 stride=0;
            void *buf=framebufferBegin(&fb,&stride);
            deck_draw(buf,stride,current,port_connected?2:ready?1:0,guitar_status_index());
            framebufferEnd(&fb);
        }
        quit=true;threadWaitForExit(&worker);
    }else app_log("Bluetooth thread error %08x",rc);
    pickup_stop();
    if(created)threadClose(&worker);
    if(capture)appletSetRequiresCaptureButtonShortPressedMessage(false);
    if(psm_open)psmExit();
    framebufferClose(&fb);
    appletSetAutoSleepDisabled(false);appletUnlockExit();
    return 0;
}
