#define _DARWIN_C_SOURCE
#include "amiibo_library.h"
#include "nfc_mcu.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static void write_file(const char *path,const void *data,size_t size) {
    FILE *f=fopen(path,"wb");assert(f);assert(fwrite(data,1,size,f)==size);fclose(f);
}
int main(void) {
    assert(amiibo_library_open("assets/library"));unsigned original=amiibo_count;
    char source[600];assert(amiibo_library_path(0,"bin",source,sizeof(source)));
    uint8_t tag[572]={0};FILE *f=fopen(source,"rb");assert(f && fread(tag,1,540,f)==540);fclose(f);
    char directory[]="/tmp/native-pro-extension-XXXXXX";assert(mkdtemp(directory));
    char path[600];snprintf(path,sizeof(path),"%s/My figure.bin",directory);write_file(path,tag,572);
    char meta[600];snprintf(meta,sizeof(meta),"%s/My figure.txt",directory);
    const char *names="Custom title\nCustom series\n";write_file(meta,names,strlen(names));
    assert(amiibo_library_scan(directory)==1);assert(amiibo_count==original);
    assert(!strcmp(amiibo_entries[0].name,"Custom title"));assert(amiibo_library_load(0));
    assert(nfc_diagnostics().present);
    write_file(path,tag,100);assert(!amiibo_library_load(0));assert(nfc_diagnostics().present);
    write_file(path,tag,572);
    char nested[600];snprintf(nested,sizeof(nested),"%s/new",directory);assert(!mkdir(nested,0700));
    char extra[650];snprintf(extra,sizeof(extra),"%s/New figure.bin",nested);
    /* Synthetic fixture only: exercises unknown catalog IDs, not game validation. */
    memset(tag+84,0x77,8);tag[87]=0;write_file(extra,tag,540);
    assert(amiibo_library_scan(directory)==2);assert(amiibo_count==original+1);
    assert(!strcmp(amiibo_entries[original].name,"New figure"));assert(amiibo_library_load(original));
    assert(amiibo_library_scan(directory)==2);assert(amiibo_count==original+1);
    char bad[650];snprintf(bad,sizeof(bad),"%s/Bad.bin",nested);write_file(bad,tag,100);
    assert(amiibo_library_scan(directory)==2);assert(amiibo_library_error()==AMIIBO_ERROR_SKIPPED_FILES);
    unlink(bad);unlink(extra);rmdir(nested);unlink(path);unlink(meta);rmdir(directory);
    puts("PASS: SD overrides, 572-byte tags, UTF-8 metadata path, nested additions, deduplication, invalid-file rejection, active tag preserved on failure");
}
