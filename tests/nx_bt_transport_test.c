// Exercise the actual Switch transport with simulated libnx IPC, not a copy.
#include <assert.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../source/nx_bt.c"
static unsigned hos=21, queries, disabled_calls, enabled_calls, sessions, gpio_writes;
static unsigned delivered, switch_in_handler;
static bool supported_value=true, refuse_open, refuse_create, fail_receive, fail_send;
static uint8_t input[4096]; static size_t input_size, input_pos, receive_limit=4096;
static uint32_t last_baud; static u64 ticks;
void app_log(const char *fmt,...) {(void)fmt;}
u64 armTicksToNs(u64 n) {return n;}
u64 armGetSystemTick(void) {return ticks+=1000000;}
void svcSleepThread(int64_t n) {ticks+=n;}
bool hosversionAtLeast(unsigned a,unsigned b,unsigned c) {(void)b;(void)c;return hos>=a;}
Result uartInitialize(void) {return 0;} void uartExit(void) {}
Result uartHasPort(int p,bool *v) {assert(hos<17 && p==1);queries++;*v=supported_value;return 0;}
Result uartIsSupportedBaudRate(int p,uint32_t b,bool *v) {(void)b;return uartHasPort(p,v);}
Result uartIsSupportedFlowControlMode(int p,int m,bool *v) {assert(m==1);return uartHasPort(p,v);}
Result uartCreatePortSession(UartPortSession *s) {if(refuse_create)return 1;assert(!s->active);s->active=1;sessions++;return 0;}
void uartPortSessionClose(UartPortSession *s) {assert(s->active);s->active=0;sessions--;}
Result uartPortSessionOpenPort(UartPortSession *s,bool *ok,int p,uint32_t b,int m,uint32_t v,bool tx,bool rx,bool rts,bool cts,void *tm,u64 tn,void *rm,u64 rn) {
    assert(s->active && p==1 && m==1 && v==0 && !tx && !rx && !rts && !cts);
    assert(tm && rm && tn==4096 && rn==4096);last_baud=b;*ok=!refuse_open;return 0;
}
Result uartPortSessionSend(UartPortSession *s,const void *p,size_t n,u64 *sent) {assert(s->active && p);*sent=n;return fail_send?1:0;}
Result uartPortSessionGetReadableLength(UartPortSession *s,u64 *n) {assert(s->active);*n=input_size-input_pos;return 0;}
Result uartPortSessionReceive(UartPortSession *s,void *p,size_t n,u64 *got) {
    assert(s->active);if(n>receive_limit)n=receive_limit;memcpy(p,input+input_pos,n);input_pos+=n;*got=n;return fail_receive?1:0;
}
Result gpioInitialize(void) {return 0;} void gpioExit(void) {}
Result gpioOpenSession2(GpioPadSession *s,uint32_t code,uint32_t access) {assert((code==0x37000002 || code==0x37000003) && access==7);s->active=1;return 0;}
void gpioPadClose(GpioPadSession *s) {assert(s->active);s->active=0;}
Result gpioPadGetDirection(GpioPadSession *s,GpioDirection *d) {assert(s->active);*d=GpioDirection_Output;return 0;}
Result gpioPadGetValue(GpioPadSession *s,GpioValue *v) {assert(s->active);*v=GpioValue_Low;return 0;}
Result gpioPadSetValue(GpioPadSession *s,GpioValue v) {assert(s->active);(void)v;gpio_writes++;return 0;}
Result btdrvInitialize(void) {return 0;} void btdrvExit(void) {}
Result btdrvDisableBluetooth(void) {disabled_calls++;return 0;}
Result btdrvEnableBluetooth(void) {enabled_calls++;return 0;}
Result splInitialize(void) {return 0;} void splExit(void) {}
Result splGetConfig(int i,u64 *v) {assert(i==5);*v=2;return 0;}
static void receive_packet(uint8_t type,uint8_t *p,uint16_t n) {
    assert(type==4 && n>=2 && p);delivered++;
    if(switch_in_handler){switch_in_handler=0;assert(nx_bt_transport()->set_baudrate(3000000)==0);}
}
static void start(void) {
    assert(nx_bt_acquire());const hci_transport_t *t=nx_bt_transport();
    t->init(nx_bt_config());t->register_packet_handler(receive_packet);assert(!t->open());assert(last_baud==115200);
}
static void finish(void) {
    nx_bt_release();assert(!sessions && !tx_memory && !rx_memory);
    assert(disabled_calls==enabled_calls);
    nx_bt_release();assert(disabled_calls==enabled_calls);
}
static void feed(const uint8_t *p,size_t n,size_t chunk) {
    memcpy(input,p,n);input_size=n;input_pos=0;receive_limit=chunk;
    while(input_pos<input_size && !nx_bt_failed())nx_bt_poll();
}
static void config(const char *s) {
    FILE *f=fopen("sdmc:/switch/amiiguitar/uart-baud.txt","w");assert(f);fputs(s,f);fclose(f);
}
int main(void) {
    char dir[]="/tmp/amiiguitar-uart-test-XXXXXX";assert(mkdtemp(dir));assert(!chdir(dir));
    assert(!mkdir("sdmc:",0700));assert(!mkdir("sdmc:/switch",0700));
    assert(!mkdir("sdmc:/switch/amiiguitar",0700));
    start();assert(queries==0 && nx_bt_config()->baudrate_main==0);finish();
    hos=16;supported_value=false;unsigned before=disabled_calls;
    assert(!nx_bt_acquire());assert(disabled_calls==before);finish();
    supported_value=true;start();assert(queries>=4);finish();hos=21;
    config("3000000\n");start();assert(nx_bt_config()->baudrate_main==3000000);
    unsigned writes=gpio_writes;
    assert(!set_baudrate(3000000) && last_baud==3000000);
    assert(!set_baudrate(115200) && last_baud==115200);
    assert(!set_baudrate(3000000) && last_baud==3000000);
    assert(gpio_writes==writes);finish();
    config("3000000 junk");start();assert(!nx_bt_config()->baudrate_main);finish();
    config("115200");start();assert(!nx_bt_config()->baudrate_main);finish();
    // Reopen failure must remain sticky even though BTstack ignores its return.
    start();refuse_open=true;assert(set_baudrate(3000000)==-1 && nx_bt_failed());
    uint8_t cmd[]={3,12,0};assert(send_packet(1,cmd,3)==-1);finish();refuse_open=false;
    start();refuse_create=true;assert(set_baudrate(3000000)==-1 && nx_bt_failed());finish();refuse_create=false;
    // Fragmented version response and unrelated events still reach BTstack.
    const uint8_t version[]={4,14,12,1,1,16,0,6,0,0,6,15,0,0,0};
    for(size_t chunk=1;chunk<=sizeof(version);chunk++) {
        start();before=delivered;feed(version,sizeof(version),chunk);assert(!nx_bt_failed() && delivered==before+1);finish();
    }
    uint8_t foreign[sizeof(version)];memcpy(foreign,version,sizeof(version));foreign[11]=9;
    start();before=delivered;feed(foreign,sizeof(foreign),1);assert(nx_bt_failed() && delivered==before);finish();
    const uint8_t rejected[]={4,14,4,1,24,252,1};
    start();before=delivered;feed(rejected,sizeof(rejected),1);assert(nx_bt_failed() && delivered==before);finish();
    const uint8_t short_reply[]={4,14,3,1,24,252};
    start();feed(short_reply,sizeof(short_reply),1);assert(nx_bt_failed());finish();
    // A speed change inside delivery discards old-session tail; new packets work.
    const uint8_t changed[]={4,14,4,1,24,252,0,0xff,0xff};
    start();switch_in_handler=1;feed(changed,sizeof(changed),4096);assert(!nx_bt_failed() && last_baud==3000000);
    before=delivered;feed(version,sizeof(version),1);assert(delivered==before+1);finish();
    start();assert(set_baudrate(4000000)==-1 && nx_bt_failed());finish();
    start();fail_send=true;assert(send_packet(1,cmd,3)==-1 && nx_bt_failed());finish();fail_send=false;
    start();fail_receive=true;feed(version,sizeof(version),1);assert(nx_bt_failed());finish();fail_receive=false;
    // Fresh acquisition clears parser/framing state after previous errors.
    start();feed(version,sizeof(version),1);assert(!nx_bt_failed());finish();
    unlink("sdmc:/switch/amiiguitar/uart-baud.txt");rmdir("sdmc:/switch/amiiguitar");rmdir("sdmc:/switch");rmdir("sdmc:");chdir("/");rmdir(dir);
    puts("PASS: real nx_bt.c; HOS 16/21, config, reopen/reset sequence, failures, fragmented H4, cleanup/reacquire");
}
