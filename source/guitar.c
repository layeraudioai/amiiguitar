#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include "btstack_event.h"
#include "hci.h"
#include "gap.h"
#include "l2cap.h"
#include "nx_bt.h"
#include "guitar_decode.h"

extern uint32_t hal_time_ms(void);
static GuitarMap map=DEFAULT_MAP;
static void load_map(void){
    static const char *actions[]={"GREEN","RED","YELLOW","BLUE","ORANGE","UP","DOWN","PLUS","MINUS","WHAMMY"};
    static const char *keys[]={"Y","X","B","A",NULL,NULL,"R","ZR","MINUS","PLUS","RS","LS",NULL,NULL,NULL,NULL,
                               "DOWN","UP","RIGHT","LEFT",NULL,NULL,"L","ZL","OFF"};
    FILE *f=fopen("sdmc:/switch/amiiguitar/guitar.txt","r");
    if(!f)f=fopen("sdmc:/switch/amiiguitar/guitar.txt","r");
    if(!f)return;
    char line[96],a[24],b[24];
    while(fgets(line,sizeof line,f)){
        if(sscanf(line,"%23s %23s",a,b)!=2 || a[0]=='#')continue;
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
// registered to amiiguitar. Only the two outgoing channels use this callback.
static enum {IDLE,SCAN,NAME,CONTROL,DATA,SETTLE,WRITE1,WRITE2,IDENTIFY,MODE,LED,PLAY,STOP} phase;
static uint16_t ctrl,intr,clock_offset;
static uint8_t repetition;
static bd_addr_t remote;
static bool candidate,valid,pending;
static uint32_t since,last;
static GuitarFrame frame;
static btstack_packet_callback_registration_t events;

static atomic_int visible;
static uint32_t scan_start;
int guitar_status_index(void){return atomic_load(&visible);}
void guitar_find(void){
    scan_start=hal_time_ms();
    if(phase==IDLE){since=scan_start-2300;atomic_store(&visible,IDLE);}
}
static bool named, rejected;
static bd_addr_t skip;
static uint32_t skip_since;
enum {FAILED=STOP+1, NO_REMOTE, INQUIRY_ERROR};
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
    valid=pending=false;
    if(phase==PLAY)scan_start=hal_time_ms();
    if(phase!=STOP) enter(IDLE);
    if(i) l2cap_disconnect(i);
    if(c) l2cap_disconnect(c);
}
static void retry(const char *reason){
    app_log("Guitar: %s (step %d)",reason,phase);
    close_guitar();
    atomic_store(&visible,FAILED);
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
    else if(phase==LED) enter(PLAY);
}
static void report(const uint8_t *p,uint16_t n){
    if(n<2 || p[0]!=0xa1)return;
    if(phase==PLAY && p[1]==0x20 && n>=5 && !(p[4]&2)){retry("extension removed");return;}
    if(p[1]==0x22 && n>=6 && p[4]==0x16 && (phase==WRITE1||phase==WRITE2)){
        if(p[5]){app_log("Guitar: write error %02x",p[5]);retry("write rejected");return;}
        request(phase==WRITE1?WRITE2:IDENTIFY);
    }else if(p[1]==0x21 && phase==IDENTIFY && n>=13){
        static const uint8_t id[]={0,0,0xa4,0x20,1,3};
        if(p[4]!=0x50 || p[5]!=0 || p[6]!=0xfa || memcmp(p+7,id,6)){
            app_log("Guitar: ID response %02x %02x %02x %02x %02x %02x",p[7],p[8],p[9],p[10],p[11],p[12]);
            retry("expected Wii Guitar Hero extension");return;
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
    }
}
static void channel_event(uint8_t type,uint16_t cid,uint8_t *p,uint16_t n){
    if(phase==STOP)return;
    if(type==L2CAP_DATA_PACKET){ if(cid==intr && intr) report(p,n);return; }
    if(type!=HCI_EVENT_PACKET || !n)return;
    if(p[0]==L2CAP_EVENT_CHANNEL_OPENED){
        uint16_t id=l2cap_event_channel_opened_get_local_cid(p);
        uint8_t status=l2cap_event_channel_opened_get_status(p);
        if(!((phase==CONTROL&&id==ctrl)||(phase==DATA&&id==intr))){
            if(!status) l2cap_disconnect(id);
            return;
        }
        if(status){
            app_log("Guitar: %s channel error %02x",guitar_status(),status);
            if(id==ctrl)ctrl=0;else intr=0;
            retry("channel failed");return;
        }
        if(phase==CONTROL){
            enter(DATA);
            if(l2cap_create_channel(channel_event,remote,0x13,128,&intr)) retry("interrupt open failed");
        }else {app_log("Guitar: interrupt open");enter(SETTLE);}
    }else if(p[0]==L2CAP_EVENT_CHANNEL_CLOSED){
        uint16_t id=l2cap_event_channel_closed_get_local_cid(p);
        if(id && (id==ctrl||id==intr)){
            if(id==ctrl)ctrl=0;else intr=0;
            retry("link closed");
        }
    }else if(p[0]==L2CAP_EVENT_CAN_SEND_NOW && pending && cid==intr) send_command();
}

static void open_remote(void){
    app_log("Guitar: opening Wii Remote");
    enter(CONTROL);
    if(l2cap_create_channel(channel_event,remote,0x11,128,&ctrl))retry("control open failed");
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
            if(!memcmp(remote,addr,6))app_log("Guitar: pairing status %02x",p[10]);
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
                retry("name read failed");break;
            }
            if(n<28 || memcmp(p+9,"Nintendo RVL-CNT-01",19)){
                reject_name();retry("not a Wii Remote");break;
            }
            open_remote();
            break;
        case HCI_EVENT_PIN_CODE_REQUEST:{
            if(phase!=CONTROL && phase!=DATA)break;
            hci_event_pin_code_request_get_bd_addr(p,addr);
            if(memcmp(addr,remote,6))break;
            // Standard Wii Remote temporary pairing with buttons 1 and 2.
            uint8_t pin[6];
            for(int i=0;i<6;i++) pin[i]=addr[5-i];
            gap_pin_code_response_binary(addr,pin,6);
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
    uint32_t age=hal_time_ms()-since;
    if(phase==IDLE && hal_time_ms()-scan_start>=30000){atomic_store(&visible,IDLE);return;}
    if(phase==IDLE && age>=(target_connected?1200u:2200u)){
        candidate=false;
        enter(SCAN);
        app_log("Guitar: scanning, press 1+2 (Switch 2 link %d)",target_connected);
        int rc=gap_inquiry_start(4);
        if(rc){app_log("Guitar: inquiry start %02x",rc);retry("inquiry busy");}
    }else if(phase==SETTLE && age>=150){
        request(WRITE1);
    }else if(phase==PLAY && age>2000) retry("reports stopped");
    else if(phase>=WRITE1 && phase<=LED && age>3000) retry("setup timed out");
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
