#include "amiibo_library.h"
#include "nfc_mcu.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv) {
    assert(argc==2);assert(amiibo_library_open(argv[1]));assert(amiibo_count>200);
    uint8_t packet[49]={0x11},reply[34],out[313],raw[540];
    for(unsigned i=0;i<amiibo_count;i++) {
        nfc_reset();assert(amiibo_library_load(i));assert(amiibo_library_active()==(int)i);
        char path[600];assert(amiibo_library_path(i,"bin",path,sizeof(path)));
        FILE *f=fopen(path,"rb");assert(f && fread(raw,1,540,f)==540);fclose(f);
        assert(nfc_power(1));uint8_t cfg[]={0x21,0,4};assert(nfc_config(cfg,3,reply));
        packet[10]=2;packet[11]=6;assert(nfc_command(packet,sizeof(packet)));
        unsigned before=nfc_completed_reads();
        nfc_peek(out);assert(!memcmp(out+67,raw,245));assert(out[312]==nfc_crc8(out,312));nfc_commit();
        nfc_peek(out);assert(!memcmp(out+7,raw+245,295));assert(out[312]==nfc_crc8(out,312));nfc_commit();
        assert(nfc_completed_reads()==before);nfc_peek(out);assert(out[7]==4);nfc_commit();
        assert(nfc_completed_reads()==before+1);nfc_commit();assert(nfc_completed_reads()==before+1);
        amiibo_library_remove();assert(!nfc_diagnostics().present);assert(amiibo_library_active()==-1);
    }
    assert(!amiibo_library_load(amiibo_count));
    assert(!amiibo_library_path(0,"../bad",(char*)raw,sizeof(raw)));
    printf("PASS: %u catalog entries, exact NFC payloads, CRC, completion after final fragment, removal\n",amiibo_count);
}
