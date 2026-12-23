// Host regression test. Uses the repository BTstack headers and simulated radio callbacks.
#include <assert.h>
#include "../source/guitar.c"
static uint32_t now;
uint32_t hal_time_ms(void){return now;}
void app_log(const char *fmt,...){(void)fmt;}
void hci_add_event_handler(btstack_packet_callback_registration_t *h){assert(h->callback==observe);}
uint16_t little_endian_read_16(const uint8_t *b,int p){return b[p]+256*b[p+1];}
uint32_t little_endian_read_24(const uint8_t *b,int p){return little_endian_read_16(b,p)+65536*b[p+2];}
void reverse_bytes(const uint8_t *b,uint8_t *d,int n){for(int i=0;i<n;i++)d[i]=b[n-1-i];}
int gap_inquiry_start(uint8_t t){assert(t==4);return 0;}
int gap_inquiry_stop(void){return 0;}
int gap_remote_name_request(const bd_addr_t a,uint8_t r,uint16_t c){(void)a;(void)r;(void)c;return 0;}
static const uint8_t *deferred;
static int busy,lookups,stores,deletes;
void gap_local_bd_addr(bd_addr_t a){memcpy(a,"ABCDEF",6);}
int gap_pin_code_response_binary(const bd_addr_t a,const uint8_t *p,uint8_t n){
    assert(!memcmp(a,remote,6)&&n==6);
    if(busy){busy--;return ERROR_CODE_COMMAND_DISALLOWED;}
    deferred=p;return 0;
}
static int db_get(bd_addr_t a,link_key_t k,link_key_type_t *t){
    (void)a;(void)k;(void)t;lookups++;return 1;
}
static void db_put(bd_addr_t a,link_key_t k,link_key_type_t t){
    (void)a;(void)k;(void)t;stores++;
}
static void db_del(bd_addr_t a){(void)a;deletes++;}
uint8_t l2cap_create_channel(btstack_packet_handler_t h,bd_addr_t a,uint16_t p,uint16_t m,uint16_t *c){
    (void)a;assert(h==channel_event && m>=23);*c=p==17?64:65;return 0;
}
uint8_t l2cap_disconnect(uint16_t c){assert(c==64||c==65);return 0;}
uint8_t l2cap_request_can_send_now_event(uint16_t c){
    uint8_t e[]={L2CAP_EVENT_CAN_SEND_NOW,2,65,0};
    channel_event(HCI_EVENT_PACKET,c,e,sizeof e);return 0;
}
static int sent;
uint8_t l2cap_send(uint16_t c,const uint8_t *b,uint16_t n){
    assert(c==65 && b[0]==0xa2);
    switch(sent++){
        case 0:assert(n==23&&b[5]==0xf0&&b[7]==0x55);break;
        case 1:assert(n==23&&b[5]==0xfb&&b[7]==0);break;
        case 2:assert(n==8&&b[1]==0x17&&b[5]==0xfa&&b[7]==6);break;
        case 3:assert(n==4&&b[1]==0x12&&b[2]==4&&b[3]==0x32);break;
        case 4:assert(n==3&&b[1]==0x11&&b[2]==16);break;
        default:assert(0);
    }
    return 0;
}
#define INPUT(a) channel_event(L2CAP_DATA_PACKET,65,a,sizeof a)
#include "input_report.h"
// Check the actual 0x30 wire layout, including the packed left Y axis.
static void check_wire(unsigned audio,bool pulse,unsigned frets,int dir,bool accepted){
    GuitarFrame g=guitar_output(audio,pulse,true);
    controller_state_t s={.right_buttons=g.buttons[0],.shared_buttons=g.buttons[1],
        .left_buttons=g.buttons[2],.left_stick_y=2048+g.y*1792/32768};
    uint8_t buf[49]={0};
    input_report_build_0x30(buf,0,&s);
    assert(buf[0]==0x30);
    assert((buf[3]&196)==((frets&2?64:0)|(frets&8?128:0)|(frets&16?4:0)));
    assert((buf[5]&192)==((frets&1?64:0)|(frets&4?128:0)));
    assert((buf[5]&3)==(map.strum_stick?0:dir<0?1:dir>0?2:0));
    int y=(buf[7]>>4)|(buf[8]<<4);
    assert(y==(map.strum_stick?2048+dir*1791:2048));
    if(accepted)guitar_report_sent();
    now+=15;
}
static void check_audio(void){
    for(int stick=0;stick<=1;stick++){
        map.strum_stick=stick;
        guitar_link(true);
        // The detector goes silent while a send is deferred.
        check_wire(5,true,5,0,false);
        check_wire(0,false,5,0,true);
        check_wire(0,false,5,-1,false);
        check_wire(0,false,5,-1,true);
        check_wire(10,true,5,-1,true);
        check_wire(0,false,10,0,true);
        check_wire(0,false,10,-1,true);
        check_wire(0,false,10,-1,true);
        check_wire(0,false,10,0,true);
        check_wire(0,false,0,0,true);
        // No retrigger while a long pulse is held.
        check_wire(31,true,31,0,true);
        for(int i=0;i<8;i++)check_wire(31,true,31,-1,true);
        check_wire(31,false,31,0,true);
        check_wire(1,true,1,0,true);
        guitar_link(false);guitar_link(true);
        check_wire(0,false,0,0,true);
        check_wire(16,true,16,0,false);
        now+=160;
        check_wire(0,false,0,0,true);
        check_wire(1,true,1,0,true);
        assert(!guitar_output(0,false,false).buttons[2]);
    }
}
static void check_wii(void){
    for(int stick=0;stick<=1;stick++){
        map.strum_stick=stick;
        guitar_link(true);
        uint8_t e[]={0xa1,0x32,0,0,0xe0,0xe0,0,15,255,255,0,0};
        // A fret follows an open bar transition by one extension packet.
        e[8]=255-64;INPUT(e);
        now+=6;e[9]=255-8;INPUT(e);
        check_wire(0,false,4,0,true);
        e[8]=255;e[9]=255;INPUT(e);
        check_wire(0,false,4,-1,true);
        check_wire(0,false,4,-1,true);
        check_wire(0,false,4,0,true);
        // Both strums and both releases arrive before the first send.
        e[8]=255-64;e[9]=255-16;INPUT(e);
        e[8]=255;e[9]=255;INPUT(e);
        e[9]=255-64-1;INPUT(e);
        e[9]=255;INPUT(e);
        check_wire(0,false,1,0,true);
        check_wire(0,false,1,-1,true);
        check_wire(0,false,1,-1,true);
        check_wire(0,false,2,0,true);
        check_wire(0,false,2,1,true);
        check_wire(0,false,2,1,true);
        check_wire(0,false,2,0,true);
        check_wire(0,false,0,0,true);
    }
    guitar_link(false);
    puts("PASS: 0x30 fret lead, D-pad and LY, two-report hold, neutral gap, retries, fast reversal, stale and cancelled strokes");
}
int main(void){
    check_audio();now=0;
    GuitarFrame g=guitar_audio(31,true);
    assert(g.buttons[0]==196&&g.buttons[2]==192&&g.y==-32767);
    g=guitar_audio(3,false);
    assert(g.buttons[0]==64&&g.buttons[2]==64&&!g.y);
    map.strum_stick=false;
    g=guitar_audio(1,true);
    assert(g.buttons[2]==65&&!g.y);
    map.strum_stick=true;
    g=guitar_audio(0,true);
    assert(!g.y&&!g.buttons[0]&&!g.buttons[2]);
    guitar_init();now=2000;guitar_tick(false);assert(phase==IDLE);
    now=2300;guitar_tick(false);assert(phase==SCAN);
    uint8_t fail[]={HCI_EVENT_COMMAND_STATUS,4,12,1,1,4};
    observe(HCI_EVENT_PACKET,0,fail,sizeof fail);
    assert(phase==IDLE&&!strcmp(guitar_status(),"Scan failed"));
    now+=2300;guitar_tick(false);assert(phase==SCAN);
    uint8_t e[270]={GAP_EVENT_INQUIRY_RESULT,[9]=4,[10]=0x05};
    observe(HCI_EVENT_PACKET,0,e,sizeof e);assert(candidate);
    e[0]=GAP_EVENT_INQUIRY_COMPLETE;observe(HCI_EVENT_PACKET,0,e,3);
    assert(phase==NAME);
    e[0]=HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE;
    strcpy((char*)e+9,"Nintendo RVL-CNT-01");
    observe(HCI_EVENT_PACKET,0,e,sizeof e);assert(phase==CONTROL);
    e[0]=L2CAP_EVENT_CHANNEL_OPENED;e[13]=64;e[14]=0;
    channel_event(HCI_EVENT_PACKET,64,e,26);assert(phase==DATA);
    e[13]=65;channel_event(HCI_EVENT_PACKET,65,e,26);
    assert(phase==SETTLE && !sent);
    now+=150;guitar_tick(false);assert(sent==1);
    now+=1250;guitar_tick(false);assert(phase==SETTLE&&init_retry==1);
    sent=0;now+=350;guitar_tick(true);assert(sent==1&&phase==WRITE1);
    uint8_t ack[]={0xa1,0x22,0,0,0x16,0};
    INPUT(ack);INPUT(ack);
    uint8_t id[]={0xa1,0x21,0,0,0x50,0,0xfa,0,0,0xa4,0x20,1,3};
    INPUT(id);assert(sent==4);
    uint8_t p[]={0xa1,0x32,0,0,0xe0,0xe0,0,15,255,255,0,0};
    for(unsigned n=0;n<sizeof p;n++)channel_event(L2CAP_DATA_PACKET,65,p,n);
    assert(!guitar_read(&g));
    INPUT(p);assert(guitar_read(&g)&&!g.x&&!g.y&&!g.rx);
    check_wii();
    unsigned masks[]={16,64,8,32,128};
    for(unsigned k=0;k<32;k++){
        p[9]=254;
        for(int j=0;j<5;j++)if(k&(1<<j))p[9]^=masks[j];
        INPUT(p);assert(guitar_read(&g));
        assert(g.buttons[0]==((k&2?64:0)|(k&8?128:0)|(k&16?4:0)));
        assert(g.buttons[2]==((k&1?64:0)|(k&4?128:0)));
        assert(g.y==32767);
    }
    p[9]=255;p[8]=255-64-16-4;p[4]=63;p[7]=26;
    INPUT(p);assert(guitar_read(&g)&&g.buttons[0]==2&&g.buttons[1]==2);
    assert(g.y==-32767&&g.x==32767&&g.rx==32767);
    map.strum_stick=false;INPUT(p);assert(guitar_read(&g)&&g.buttons[2]==1&&!g.y);
    now+=151;assert(!guitar_read(&g)&&!g.buttons[0]&&!g.rx);
    INPUT(p);assert(guitar_read(&g));
    uint8_t close[]={L2CAP_EVENT_CHANNEL_CLOSED,2,65,0};
    channel_event(HCI_EVENT_PACKET,65,close,sizeof close);
    assert(phase==IDLE&&!guitar_read(&g));
    now+=1500;guitar_tick(true);assert(phase==SCAN);
    memset(e,0,sizeof e);
    e[0]=GAP_EVENT_INQUIRY_RESULT;
    e[25]=1;e[26]=19;
    memcpy(e+27,"Nintendo RVL-CNT-01",19);
    observe(HCI_EVENT_PACKET,0,e,46);assert(candidate && named);
    e[0]=GAP_EVENT_INQUIRY_COMPLETE;
    observe(HCI_EVENT_PACKET,0,e,3);assert(phase==CONTROL);
    static const btstack_link_key_db_t db={.get_link_key=db_get,.put_link_key=db_put,.delete_link_key=db_del};
    const btstack_link_key_db_t *bonds=guitar_bonds(&db);
    bd_addr_t host={3,6,5,8,4,1};
    memcpy(remote,"123456",6);
    link_key_t key={0};link_key_type_t kind=COMBINATION_KEY;
    assert(!bonds->get_link_key(remote,key,&kind));
    bonds->put_link_key(remote,key,kind);bonds->delete_link_key(remote);
    assert(!stores&&!deletes&&!lookups);
    assert(bonds->get_link_key(host,key,&kind));
    bonds->put_link_key(host,key,kind);assert(stores==1&&lookups==1);
    uint8_t pin_req[]={HCI_EVENT_PIN_CODE_REQUEST,6,'6','5','4','3','2','1'};
    observe(HCI_EVENT_PACKET,0,pin_req,7);assert(!deferred);
    pin_req[2]='0';observe(HCI_EVENT_PACKET,0,pin_req,8);assert(!deferred);
    pin_req[2]='6';busy=1;
    observe(HCI_EVENT_PACKET,0,pin_req,8);assert(pin_wait&&!deferred);
    now+=10;guitar_tick(true);assert(!pin_wait&&deferred&&!memcmp(deferred,"654321",6));
    uint8_t refused[26]={L2CAP_EVENT_CHANNEL_OPENED,24,L2CAP_CONNECTION_RESPONSE_RESULT_REFUSED_SECURITY,[13]=64};
    channel_event(HCI_EVENT_PACKET,64,refused,26);
    assert(phase==IDLE&&strstr(guitar_detail(),"0x66"));
    sync_mode=true;open_remote();
    assert(bonds->get_link_key(remote,key,&kind));
    observe(HCI_EVENT_PACKET,0,pin_req,8);assert(!memcmp(deferred,"FEDCBA",6));
    channel_event(HCI_EVENT_PACKET,64,refused,26);
    open_remote();assert(!bonds->get_link_key(remote,key,&kind));
    bonds->put_link_key(remote,key,kind);
    assert(bonds->get_link_key(remote,key,&kind)&&stores==2);
    guitar_stop();assert(phase==STOP);
    puts("PASS: deferred guest PIN, busy queue, SYNC mode, stale key recovery and receiver bond isolation");
    puts("Simulated dual-channel setup, 32 fret chords, axes, disconnect and rescan passed.");
}
