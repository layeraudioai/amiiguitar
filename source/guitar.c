#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include "btstack_event.h"
#include "hci.h"
#include "gap.h"
#include "l2cap.h"
#include "nx_bt.h"
#include "guitar_decode.h"
#include "settings.h"
#include "guitar_bonds.h"
static bool sync_mode;

extern uint32_t hal_time_ms(void);
static GuitarMap map=DEFAULT_MAP;
static int lead=1,hold=2,late=15,expiry=150;
static void load_map(void){
    map=(GuitarMap)DEFAULT_MAP;
    lead=1;hold=2;late=15;expiry=150;sync_mode=false;
    static const char *actions[]={"GREEN","RED","YELLOW","BLUE","ORANGE","UP","DOWN","PLUS","MINUS","WHAMMY"};
    static const char *keys[]={"Y","X","B","A",NULL,NULL,"R","ZR","MINUS","PLUS","RS","LS",NULL,NULL,NULL,NULL,
                               "DOWN","UP","RIGHT","LEFT",NULL,NULL,"L","ZL","OFF"};
    FILE *f=fopen("sdmc:/switch/riitarrd/guitar.txt","r");
    if(!f)return;
    char line[96],a[24],b[24];
    while(fgets(line,sizeof line,f)){
        if(sscanf(line,"%23s %23s",a,b)!=2 || a[0]=='#')continue;
        char *tail;
        long value=strtol(b,&tail,10);
        if(!*tail){
            if(!strcmp(a,"LEAD_REPORTS")&&value>=0&&value<=3)lead=value;
            if(!strcmp(a,"HOLD_REPORTS")&&value>=2&&value<=6)hold=value;
            if(!strcmp(a,"LATE_MS")&&value>=0&&value<=40)late=value;
            if(!strcmp(a,"EXPIRY_MS")&&value>=150&&value<=400)expiry=value;
        }
        if(!strcmp(a,"WII_PAIR"))sync_mode=!strcmp(b,"SYNC");
        if(!strcmp(a,"STRUM")) map.strum_stick=!strcmp(b,"LY");
        if(!strcmp(a,"AXIS") && (!strcmp(b,"RX")||!strcmp(b,"RY")||!strcmp(b,"-RX")||
                                  !strcmp(b,"-RY")||!strcmp(b,"OFF"))) strcpy(map.axis,b);
        if(!strcmp(a,"REST")||!strcmp(a,"FULL")){
            char *end;
            long n=strtol(b,&end,10);
            if(!*end && n>=0 && n<=31){
                if(!strcmp(a,"REST")) map.rest=n;
                else map.full=n;
            }
        }
        for(int i=0;i<ACTIONS;i++) if(!strcmp(a,actions[i]))
            for(int j=0;j<=G_OFF;j++) if(keys[j]&&!strcmp(b,keys[j])) map.key[i]=j;
    }
    fclose(f);
    if(map.rest==map.full){map.rest=15;map.full=26;}
}

// All state belongs to the Bluetooth worker. Incoming HID services remain
// registered to riitarrd. Only the two outgoing channels use this callback.
static enum {IDLE,SCAN,NAME,CONTROL,DATA,SETTLE,WRITE1,WRITE2,IDENTIFY,MODE,LED,PLAY,STOP} phase;
static uint16_t ctrl,intr,clock_offset;
static uint8_t repetition;
static bd_addr_t remote;
static bool candidate,valid,pending;
static uint32_t since,last;
static GuitarFrame frame;
// The Bluetooth worker owns both producers and the HID send callback.
// Snapshot edges at input time. Advance only on accepted gameplay reports.
enum { WII_INPUT, MIC_INPUT, STROKES=4 };
typedef struct {
    unsigned frets,source;
    int direction;
    uint32_t time;
} Stroke;
static struct {
    Stroke queue[STROKES];
    unsigned count,frets[2];
    int step;
    int held[2];
    bool prepared,connected;
} timing;
static GuitarFrame extras;

void guitar_link(bool up){
    memset(&timing,0,sizeof timing);
    timing.connected=up;
}
static void discard_input(unsigned source){
    timing.held[source]=0;
    timing.frets[source]=0;
    unsigned keep=0;
    for(unsigned i=0;i<timing.count;i++){
        if(timing.queue[i].source!=source)timing.queue[keep++]=timing.queue[i];
        else if(!i){timing.step=0;timing.prepared=false;}
    }
    timing.count=keep;
}
static void capture_stroke(unsigned source,unsigned frets,int direction){
    int last_dir=timing.held[source];
    timing.held[source]=direction;
    timing.frets[source]=frets;
    if(!timing.connected||!direction)return;
    if(direction==last_dir){
        // Wii reports can split a bar press and its frets across packets.
        // Complete an open stroke only before its lead has gone out.
        if(source==WII_INPUT&&frets&&timing.count){
            unsigned i=timing.count-1;
            Stroke *s=&timing.queue[i];
            if(s->source==source&&!s->frets&&(i||!timing.step)&&
               hal_time_ms()-s->time<=(unsigned)late){
                s->frets=frets;
                if(!i)timing.prepared=false;
            }
        }
        return;
    }
    // On overflow retain the active stroke and replace the newest pending one.
    unsigned slot=timing.count<STROKES?timing.count++:STROKES-1;
    timing.queue[slot]=(Stroke){frets,source,direction,hal_time_ms()};
}
static void pop_stroke(void){
    timing.count--;
    memmove(timing.queue,timing.queue+1,timing.count*sizeof(Stroke));
    timing.step=0;
    timing.prepared=false;
}
void guitar_report_sent(void){
    if(!timing.prepared)return;
    timing.prepared=false;
    // One fret-only lead, two pressed reports, one fret-only release.
    // The following lead can double as the release between fast strokes.
    timing.step++;
    if(timing.step==lead+hold+1||(lead&&timing.step==lead+hold&&timing.count>1))pop_stroke();
}
static void capture_extension(const uint8_t *d){
    GuitarMap other=map;
    for(int i=GREEN;i<=STRUM_DOWN;i++)other.key[i]=G_OFF;
    guitar_decode(&extras,d,&other);
    if(map.strum_stick)extras.y=0;
    unsigned frets=0;
    static const uint8_t fret_bit[]={16,64,8,32,128};
    for(int i=0;i<5;i++)if(!(d[5]&fret_bit[i]))frets|=1u<<i;
    capture_stroke(WII_INPUT,frets,(!(d[5]&1))-(!(d[4]&64)));
}

static btstack_packet_callback_registration_t events;

static atomic_int visible;
enum {FAILED=STOP+1, NO_REMOTE, INQUIRY_ERROR};
static uint32_t scan_start;
// One Wii link at a time. Guest pairing must request a fresh PIN even
// when an older build saved a temporary key for this same controller.
static bool session_sync,refresh_sync;
static bd_addr_t refresh_addr;
static const btstack_link_key_db_t *storage;
static btstack_link_key_db_t routed;
static bool wii_peer(const bd_addr_t a){
    return phase>=CONTROL&&phase<=PLAY&&!memcmp(remote,a,6);
}
static int lookup_key(bd_addr_t a,link_key_t key,link_key_type_t *type){
    if(wii_peer(a)&&(!session_sync||(refresh_sync&&!memcmp(a,refresh_addr,6))))return 0;
    return storage->get_link_key(a,key,type);
}
static void store_key(bd_addr_t a,link_key_t key,link_key_type_t type){
    if(wii_peer(a)){
        if(!session_sync)return;
        if(refresh_sync&&!memcmp(a,refresh_addr,6))refresh_sync=false;
    }
    storage->put_link_key(a,key,type);
}
static void erase_key(bd_addr_t a){
    if(!wii_peer(a)||session_sync)storage->delete_link_key(a);
}
const btstack_link_key_db_t *guitar_bonds(const btstack_link_key_db_t *db){
    storage=db;
    routed=*db;
    routed.get_link_key=lookup_key;
    routed.put_link_key=store_key;
    routed.delete_link_key=erase_key;
    return &routed;
}

// BTstack retains pin_data until a command credit is available.
static uint8_t pairing_pin[6];
static bool pin_wait;
static uint32_t pin_start;
static char last_error[32];
static uint8_t failure_code;
static unsigned init_retry;
static void need_fresh_sync(void){
    if(!session_sync)return;
    memcpy(refresh_addr,remote,6);
    refresh_sync=true;
}
const char *guitar_detail(void){
    if(phase==PLAY||phase==STOP)return "";
    if(sync_mode&&(phase==SCAN||atomic_load(&visible)==NO_REMOTE))return "Press red SYNC";
    if(phase==IDLE||phase==SCAN)return last_error;
    return "";
}

int guitar_status_index(void){return atomic_load(&visible);}
void guitar_find(void){
    scan_start=hal_time_ms();
    if(phase==IDLE){since=scan_start-2300;atomic_store(&visible,IDLE);}
}
static bool named, rejected;
static bd_addr_t skip;
static uint32_t skip_since;
const char *guitar_status(void){
    static const char *const labels[]={
        "Waiting", "Press 1 + 2", "Checking name", "Opening control",
        "Opening data", "Remote linked", "Init 1", "Init 2", "Checking guitar",
        "Waiting for data", "Setting LED", "Live", "Stopped",
        "Retrying", "No remote - press 1 + 2", "Scan failed"
    };
    return labels[atomic_load(&visible)];
}
static void enter(int state){
    phase=state;
    since=hal_time_ms();
    atomic_store(&visible,state);
}
static void reject_name(void){
    memcpy(skip,remote,6);
    skip_since=hal_time_ms();
    rejected=true;
}
static void close_guitar(void){
    uint16_t i=intr,c=ctrl;
    intr=ctrl=0;
    valid=pending=pin_wait=false;
    discard_input(WII_INPUT);
    if(phase==PLAY)scan_start=hal_time_ms();
    if(phase!=STOP) enter(IDLE);
    if(i) l2cap_disconnect(i);
    if(c) l2cap_disconnect(c);
}
static void retry(const char *reason){
    app_log("Guitar: %s (step %d, status %02x)",reason,phase,failure_code);
    if(failure_code)snprintf(last_error,sizeof last_error,"%.19s  0x%02X",guitar_status(),failure_code);
    else snprintf(last_error,sizeof last_error,"%.26s",reason);
    failure_code=0;
    close_guitar();
    atomic_store(&visible,FAILED);
}
static void submit_pin(void){
    int rc=gap_pin_code_response_binary(remote,pairing_pin,sizeof pairing_pin);
    pin_wait=rc==ERROR_CODE_COMMAND_DISALLOWED;
    if(pin_wait&&hal_time_ms()-pin_start<500)return;
    app_log("Guitar: pairing response mode=%s status=%02x",session_sync?"SYNC":"1+2",rc);
    if(rc){failure_code=rc;retry("pairing busy");}
}
static void request(int step){
    enter(step);
    pending=true;
    if(l2cap_request_can_send_now_event(intr)) retry("send request failed");
}
static void send_command(void){
    uint8_t buf[23]={0xa2,0x16,4,0xa4,0,0xf0,1,0x55};
    unsigned len=sizeof buf;
    pending=false;
    switch(phase){
        case WRITE1: break;
        case WRITE2: buf[5]=0xfb;buf[7]=0;break;
        case IDENTIFY: buf[1]=0x17;buf[5]=0xfa;buf[6]=0;buf[7]=6;len=8;break;
        case LED: buf[1]=0x11;buf[2]=0x10;len=3;break;
        case MODE: buf[1]=0x12;buf[2]=4;buf[3]=0x32;len=4;break;
        default:return;
    }
    if(l2cap_send(intr,buf,len)) retry("send failed");
    else if(phase==LED){last_error[0]=0;enter(PLAY);}
}
static void retry_extension(const char *reason){
    if(init_retry){retry(reason);return;}
    init_retry++;
    app_log("Guitar: %s at step %d, retrying extension on existing link",reason,phase);
    pending=false;
    enter(SETTLE);
}
static void report(const uint8_t *p,uint16_t n){
    if(n<2 || p[0]!=0xa1)return;
    if(phase==PLAY && p[1]==0x20 && n>=5 && !(p[4]&2)){retry("extension removed");return;}
    if(p[1]==0x22 && n>=6 && p[4]==0x16 && (phase==WRITE1||phase==WRITE2)){
        if(p[5]){app_log("Guitar: write error %02x",p[5]);retry_extension("write rejected");return;}
        request(phase==WRITE1?WRITE2:IDENTIFY);
    }else if(p[1]==0x21 && phase==IDENTIFY && n>=13){
        static const uint8_t id[]={0,0,0xa4,0x20,1,3};
        if(p[4]!=0x50 || p[5]!=0 || p[6]!=0xfa || memcmp(p+7,id,6)){
            app_log("Guitar: ID response %02x %02x %02x %02x %02x %02x",p[7],p[8],p[9],p[10],p[11],p[12]);
            retry_extension("Check guitar plug");return;
        }
        request(MODE);
    }else if(p[1]==0x32 && n>=12 && (phase==MODE||phase==LED||phase==PLAY)){
        if(!guitar_decode(&frame,p+4,&map)){valid=false;return;}
        last=hal_time_ms();
        if(phase==MODE){
            app_log("Guitar: live reports");
            request(LED);
        }else if(phase==PLAY)since=last;
        valid=phase==PLAY;
        if(valid)capture_extension(p+4);
    }
}
static void channel_event(uint8_t type,uint16_t cid,uint8_t *p,uint16_t n){
    if(phase==STOP)return;
    if(type==L2CAP_DATA_PACKET){ if(cid==intr && intr) report(p,n);return; }
    if(type!=HCI_EVENT_PACKET || !n)return;
    if(p[0]==L2CAP_EVENT_CHANNEL_OPENED){
        if(n<15)return;
        uint16_t id=l2cap_event_channel_opened_get_local_cid(p);
        uint8_t status=l2cap_event_channel_opened_get_status(p);
        if(!((phase==CONTROL&&id==ctrl)||(phase==DATA&&id==intr))){
            if(!status) l2cap_disconnect(id);
            return;
        }
        if(status){
            app_log("Guitar: %s channel error %02x",guitar_status(),status);
            if(status==L2CAP_CONNECTION_PIN_OR_LINK_KEY_MISSING||
               status==L2CAP_CONNECTION_RESPONSE_RESULT_REFUSED_SECURITY||
               status==ERROR_CODE_AUTHENTICATION_FAILURE||status==ERROR_CODE_PIN_OR_KEY_MISSING)
                need_fresh_sync();
            if(!failure_code)failure_code=status;
            if(id==ctrl)ctrl=0;else intr=0;
            retry("channel failed");return;
        }
        if(phase==CONTROL){
            enter(DATA);
            int rc=l2cap_create_channel(channel_event,remote,0x13,128,&intr);
            if(rc){failure_code=rc;retry("interrupt open failed");}
        }else {app_log("Guitar: interrupt open");enter(SETTLE);}
    }else if(p[0]==L2CAP_EVENT_CHANNEL_CLOSED){
        if(n<4)return;
        uint16_t id=l2cap_event_channel_closed_get_local_cid(p);
        if(id && (id==ctrl||id==intr)){
            if(id==ctrl)ctrl=0;else intr=0;
            retry("link closed");
        }
    }else if(p[0]==L2CAP_EVENT_CAN_SEND_NOW && pending && cid==intr) send_command();
}

static void open_remote(void){
    session_sync=sync_mode;
    failure_code=0;pin_wait=false;init_retry=0;
    app_log("Guitar: opening Wii Remote (%s)",session_sync?"SYNC":"1+2");
    enter(CONTROL);
    int rc=l2cap_create_channel(channel_event,remote,0x11,128,&ctrl);
    if(rc){failure_code=rc;retry("control open failed");}
}

static void observe(uint8_t type,uint16_t cid,uint8_t *p,uint16_t n){
    (void)cid;
    if(type!=HCI_EVENT_PACKET||!n||phase==STOP)return;
    bd_addr_t addr;
    switch(p[0]){
        case HCI_EVENT_COMMAND_STATUS:
            if(n>=6 && p[2]){
                uint16_t op=hci_event_command_status_get_command_opcode(p);
                app_log("Guitar: HCI %04x status %02x during %s",op,p[2],guitar_status());
                if(op==0x0401 && phase==SCAN){
                    retry("radio declined inquiry");
                    atomic_store(&visible,INQUIRY_ERROR);
                }
            }
            break;
        case GAP_EVENT_PAIRING_COMPLETE:
            if(n<11 || phase<CONTROL)break;
            gap_event_pairing_complete_get_bd_addr(p,addr);
            if(wii_peer(addr)){
                pin_wait=false;
                failure_code=gap_event_pairing_complete_get_status(p);
                if(failure_code)need_fresh_sync();
                app_log("Guitar: pairing status %02x",failure_code);
            }
            break;
        case GAP_EVENT_INQUIRY_RESULT:{
            if(phase!=SCAN || candidate || n<27)break;
            uint32_t cod=gap_event_inquiry_result_get_class_of_device(p);
            gap_event_inquiry_result_get_bd_addr(p,addr);
            if(rejected && hal_time_ms()-skip_since<12000 && !memcmp(addr,skip,6))break;
            unsigned len=gap_event_inquiry_result_get_name_len(p);
            named=gap_event_inquiry_result_get_name_available(p) && len>=19 &&
                27+len<=n && !memcmp(p+27,"Nintendo RVL-CNT-01",19);
            // Service bits differ across remotes. Confirm the name before opening HID.
            unsigned kind=cod&0xfff;
            app_log("Guitar: discovery class %06x known name %d",(unsigned)cod,named);
            if(!named && kind!=0x504 && kind!=0x508)break;
            if(!named && len>=19 && 27+len<=n && gap_event_inquiry_result_get_name_available(p))break;
            memcpy(remote,addr,6);
            repetition=gap_event_inquiry_result_get_page_scan_repetition_mode(p);
            clock_offset=gap_event_inquiry_result_get_clock_offset(p)|0x8000;
            candidate=true;
            gap_inquiry_stop();
            break;
        }
        case GAP_EVENT_INQUIRY_COMPLETE:
            if(phase!=SCAN)break;
            if(!candidate){
                app_log("Guitar: no matching remote this scan");
                enter(IDLE);atomic_store(&visible,NO_REMOTE);break;
            }
            if(named){open_remote();break;}
            enter(NAME);
            if(gap_remote_name_request(remote,repetition,clock_offset))retry("name request failed");
            break;
        case HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE:
            if(phase!=NAME||n<9)break;
            hci_event_remote_name_request_complete_get_bd_addr(p,addr);
            if(memcmp(addr,remote,6))break;
            if(p[2]){
                app_log("Guitar: name status %02x",p[2]);
                failure_code=p[2];retry("name read failed");break;
            }
            if(n<28 || memcmp(p+9,"Nintendo RVL-CNT-01",19)){
                reject_name();retry("not a Wii Remote");break;
            }
            open_remote();
            break;
        case HCI_EVENT_PIN_CODE_REQUEST:{
            if(n<8)break;
            hci_event_pin_code_request_get_bd_addr(p,addr);
            if(!wii_peer(addr)||pin_wait)break;
            bd_addr_t source;
            if(session_sync)gap_local_bd_addr(source);
            else memcpy(source,addr,6);
            reverse_bytes(source,pairing_pin,6);
            pin_start=hal_time_ms();
            submit_pin();
            break;
        }
    }
}
void guitar_init(void){
    scan_start=hal_time_ms();
    load_map();
    events.callback=observe;
    hci_add_event_handler(&events);
    enter(IDLE);
}
void guitar_tick(bool target_connected){
    if(pin_wait){submit_pin();return;}
    uint32_t age=hal_time_ms()-since;
    if(phase==IDLE && hal_time_ms()-scan_start>=30000){if(!*last_error)atomic_store(&visible,IDLE);return;}
    if(phase==IDLE && age>=(target_connected?1200u:2200u)){
        candidate=false;
        enter(SCAN);
        app_log("Guitar: scanning, press 1+2 (Switch 2 link %d)",target_connected);
        int rc=gap_inquiry_start(4);
        if(rc){app_log("Guitar: inquiry start %02x",rc);retry("inquiry busy");}
    }else if(phase==SETTLE && age>=(init_retry?350u:150u)){
        request(WRITE1);
    }else if(phase==PLAY && age>2000) retry("reports stopped");
    else if(phase>=WRITE1&&phase<=MODE&&!pending&&age>1200&&init_retry==0){
        retry_extension("No extension response");
    }else if(phase>=WRITE1&&phase<=LED&&age>3000)retry("setup timed out");
    else if(phase>=SCAN && phase<=DATA && age>15000){
        if(phase==SCAN)gap_inquiry_stop();
        retry("connection timed out");
    }
}
bool guitar_read(GuitarFrame *out){
    if(phase==PLAY && valid && hal_time_ms()-last<150){*out=frame;return true;}
    *out=(GuitarFrame){0};
    return false;
}
void guitar_stop(void){
    bool scanning=phase==SCAN;
    enter(STOP);
    if(scanning)gap_inquiry_stop();
    close_guitar();
}

// Called on the Bluetooth thread. Both sources share the same configured keys.
GuitarFrame guitar_audio(unsigned mask,bool strum){
    GuitarFrame g={0};
    if(!mask)return g;
    for(int i=0;i<5;i++)if(mask&(1u<<i)){
        unsigned key=map.key[i];
        if(key<G_OFF)g.buttons[key/8]|=1u<<(key%8);
    }
    if(strum){
        unsigned key=map.key[STRUM_DOWN];
        if(map.strum_stick)g.y=-32767;
        else if(key<G_OFF)g.buttons[key/8]|=1u<<(key%8);
    }
    return g;
}

// A physical hold can outlast the minimum pulse. Preserve the live
// joystick, whammy and menu buttons even while a fret snapshot is active.
GuitarFrame guitar_output(unsigned mask,bool strum,bool mic_active){
    GuitarFrame unused;
    bool live=guitar_read(&unused);
    if(!live)discard_input(WII_INPUT);
    if(!mic_active)discard_input(MIC_INPUT);
    else capture_stroke(MIC_INPUT,mask,mask&&strum?-1:0);
    uint32_t now=hal_time_ms();
    while(timing.count&&now-timing.queue[0].time>=(unsigned)expiry)pop_stroke();
    GuitarFrame out=live?extras:(GuitarFrame){0};
    unsigned frets=timing.frets[0]|timing.frets[1];
    int direction=timing.held[0]?timing.held[0]:timing.held[1];
    if(timing.count){
        Stroke s=timing.queue[0];
        bool sustained=timing.step==lead+hold&&timing.count==1&&
                       timing.held[s.source]==s.direction;
        if(!sustained){
            frets=s.frets|timing.frets[1-s.source];
            direction=timing.step>=lead&&timing.step<lead+hold?s.direction:0;
        }
        timing.prepared=true;
    }
    GuitarFrame buttons=guitar_audio(frets,false);
    for(int i=0;i<3;i++)out.buttons[i]|=buttons.buttons[i];
    if(direction){
        unsigned key=map.key[direction>0?STRUM_UP:STRUM_DOWN];
        if(map.strum_stick)out.y=direction*32767;
        else if(key<G_OFF)out.buttons[key/8]|=1u<<(key%8);
    }
    return out;
}

void guitar_export(Preferences *p){
    p->guitar=map;p->lead=lead;p->hold=hold;p->late=late;p->expiry=expiry;p->sync_mode=sync_mode;
}
void guitar_reload(void){
    load_map();guitar_link(timing.connected);valid=false;
}
