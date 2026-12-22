#include <assert.h>
#include <stdio.h>
#include "switch_proto.h"
#include "controller_state.h"
#include "input_report.h"
#include "hid_transport.h"
uint8_t g_esp32_mac[6];
static int count;
uint32_t btstack_run_loop_get_time_ms(void){return 0;}
void app_log(const char *fmt,...){(void)fmt;}
void hid_transport_send_input_report(const uint8_t *data,uint16_t len){
    assert(len==49 && data[0]==0x21);count++;
}
int main(void){
    controller_state_t *s=controller_state_get();
    controller_state_init(s);switch_proto_init();
    uint8_t msg[49]={1};
    for(int i=32;i<=34;i++){msg[10]=i;switch_proto_handle_output(msg,sizeof msg);}
    msg[0]=17;switch_proto_handle_output(msg,sizeof msg);
    msg[0]=1;msg[10]=3;msg[11]=49;switch_proto_handle_output(msg,sizeof msg);
    assert(!count&&!switch_proto_stream_enabled());
    msg[11]=48;switch_proto_handle_output(msg,sizeof msg);
    assert(count==1&&switch_proto_stream_enabled()&&switch_proto_get_stream_mode()==STREAM_MODE_0x30);
    s->right_buttons=8;s->left_buttons=64;
    input_report_build_0x30(msg,0,s);
    assert(msg[0]==48 && (msg[3]&8) && (msg[5]&64));
    puts("PASS: unsupported peripheral commands ignored, standard controller streaming");
}
