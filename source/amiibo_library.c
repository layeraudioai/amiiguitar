/* Catalog IDs/layout: https://github.com/N3evin/AmiiboAPI
 * Raw NTAG215 transport: JereDev port, see vendor/switch-pro-port/nfc_mcu.c.
 * Read-only library: never modify dumps or fabricate missing tag bytes.
 */
#include "amiibo_library.h"
#include "nfc_mcu.h"
#include "nfc_access.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
AmiiboEntry amiibo_entries[AMIIBO_MAX];
unsigned amiibo_count;
char amiibo_games[AMIIBO_GAME_MAX][160];
unsigned amiibo_game_count;
static unsigned use_counter;
static char library_root[512];
static AmiiboError error;
static unsigned skipped;
static int active=-1;
bool amiibo_library_open(const char *root) {
    nfc_access_lock();nfc_unload();nfc_access_unlock();
    amiibo_count=0;amiibo_game_count=0;active=-1;error=AMIIBO_ERROR_NONE;
    if(strlen(root)>=sizeof(library_root))return false;
    strcpy(library_root,root);
    char path[600];snprintf(path,sizeof(path),"%s/catalog.tsv",root);
    FILE *f=fopen(path,"r");if(!f){error=AMIIBO_ERROR_NOT_INSTALLED;return false;}
    char line[512];
    while(fgets(line,sizeof(line),f) && amiibo_count<AMIIBO_MAX) {
        line[strcspn(line,"\r\n")]=0;
        AmiiboEntry e={0};
        if(sscanf(line,"%16[^\t]\t%u\t%127[^\t]\t%95[^\n]",e.id,&e.type,e.name,e.series)!=4 || strlen(e.id)!=16)continue;
        bool valid=true;
        for(unsigned i=0;i<16;i++) {
            if(!isxdigit((unsigned char)e.id[i]))valid=false;
            else e.id[i]=(char)tolower((unsigned char)e.id[i]);
        }
        if(valid)amiibo_entries[amiibo_count++]=e;
    }
    fclose(f);return amiibo_count>0;
}
static unsigned scan_directory(const char *directory,unsigned depth,unsigned *rejected) {
    if(depth>8)return 0;
    DIR *dir=opendir(directory);if(!dir)return 0;
    unsigned added=0;struct dirent *entry;
    while((entry=readdir(dir))) {
        if(entry->d_name[0]=='.')continue;
        char path[600];int length=snprintf(path,sizeof(path),"%s/%s",directory,entry->d_name);
        if(length<0 || (size_t)length>=sizeof(path)){(*rejected)++;continue;}
        struct stat st;if(lstat(path,&st))continue;
        if(S_ISDIR(st.st_mode)){added+=scan_directory(path,depth+1,rejected);continue;}
        if(!S_ISREG(st.st_mode) || length<4 || strcasecmp(path+length-4,".bin"))continue;
        if((st.st_size!=540 && st.st_size!=572) || length-4>=512){(*rejected)++;continue;}
        uint8_t header[92];FILE *f=fopen(path,"rb");if(!f){(*rejected)++;continue;}
        bool read=fread(header,1,sizeof(header),f)==sizeof(header);fclose(f);
        if(!read){(*rejected)++;continue;}
        char id[17];for(unsigned j=0;j<8;j++)snprintf(id+2*j,3,"%02x",header[84+j]);
        unsigned i=0;while(i<amiibo_count && strcmp(amiibo_entries[i].id,id))i++;
        if(i==amiibo_count) {
            if(amiibo_count==AMIIBO_MAX){(*rejected)++;continue;}
            AmiiboEntry *e=&amiibo_entries[amiibo_count++];memset(e,0,sizeof(*e));
            strcpy(e->id,id);e->type=header[87];
            snprintf(e->name,sizeof(e->name),"%.*s",(int)strlen(entry->d_name)-4,entry->d_name);
        }
        AmiiboEntry *e=&amiibo_entries[i];
        memcpy(e->custom_base,path,length-4);e->custom_base[length-4]=0;
        /* Optional UTF-8 companion: first line = name, second = series. */
        snprintf(path,sizeof(path),"%s.txt",e->custom_base);f=fopen(path,"r");
        if(f) {
            char line[256];
            if(fgets(line,sizeof(line),f)){line[strcspn(line,"\r\n")]=0;if(*line)snprintf(e->name,sizeof(e->name),"%.*s",127,line);}
            if(fgets(line,sizeof(line),f)){line[strcspn(line,"\r\n")]=0;if(*line)snprintf(e->series,sizeof(e->series),"%.*s",95,line);}
            fclose(f);
        }
        added++;
    }
    closedir(dir);return added;
}
unsigned amiibo_library_scan(const char *directory) {
    unsigned rejected=0,added=scan_directory(directory,0,&rejected);
    skipped=rejected;
    if(rejected)error=AMIIBO_ERROR_SKIPPED_FILES;
    else if(added>0)error=AMIIBO_ERROR_NONE;
    return added;
}
bool amiibo_library_path(unsigned index,const char *ext,char *out,size_t size) {
    if(index>=amiibo_count || (strcmp(ext,"bin") && strcmp(ext,"png")))return false;
    AmiiboEntry *e=&amiibo_entries[index];
    if(*e->custom_base) {
        int n=snprintf(out,size,"%s.%s",e->custom_base,ext);
        if(n<0 || (size_t)n>=size)return false;
        struct stat st;
        if(!strcmp(ext,"bin") || !stat(out,&st))return true;
    }
#ifdef __SWITCH__
    if(!strcmp(ext,"png")) {
        int n=snprintf(out,size,"sdmc:/switch/amiiguitar/cache/amiibo/%s.png",amiibo_entries[index].id);
        struct stat st;
        if(n>0 && (size_t)n<size && !stat(out,&st) && st.st_size>100)return true;
    }
#endif
    int n=snprintf(out,size,"%s/%s.%s",library_root,amiibo_entries[index].id,ext);
    return n>=0 && (size_t)n<size;
}
bool amiibo_library_load(unsigned index) {
    char path[600];uint8_t data[573];
    if(!amiibo_library_path(index,"bin",path,sizeof(path)))return false;
    FILE *f=fopen(path,"rb");if(!f){error=AMIIBO_ERROR_TAG_MISSING;return false;}
    size_t n=fread(data,1,sizeof(data),f);bool bad=ferror(f);fclose(f);
    if(bad || (n!=540 && n!=572)){error=AMIIBO_ERROR_TAG_SIZE;return false;}
    char id[17];for(unsigned i=0;i<8;i++)snprintf(id+2*i,3,"%02x",data[84+i]);
    if(strcmp(id,amiibo_entries[index].id)){error=AMIIBO_ERROR_TAG_MISMATCH;return false;}
    nfc_access_lock();bool loaded=nfc_load(data,NFC_TAG_SIZE);nfc_access_unlock();
    if(!loaded)return false;
    active=(int)index;amiibo_entries[index].last_used=++use_counter;error=AMIIBO_ERROR_NONE;return true;
}
void amiibo_library_remove(void){nfc_access_lock();nfc_unload();nfc_access_unlock();active=-1;error=AMIIBO_ERROR_NONE;}
int amiibo_library_active(void){return active;}
AmiiboError amiibo_library_error(void){return error;}
unsigned amiibo_library_skipped(void){return skipped;}

/* Compatibility source: https://github.com/N3evin/AmiiboAPI/blob/master/database/games_info.json */
void amiibo_library_games(const char *path) {
    FILE *f=fopen(path,"r");if(!f)return;
    char line[512],name[160],id[17];unsigned ignored;
    while(fgets(line,sizeof(line),f)) {
        line[strcspn(line,"\r\n")]=0;
        if(sscanf(line,"%u\t%159[^\t]\t%16s",&ignored,name,id)!=3)continue;
        for(unsigned i=0;id[i];i++)id[i]=(char)tolower((unsigned char)id[i]);
        unsigned game=0;while(game<amiibo_game_count && strcmp(amiibo_games[game],name))game++;
        if(game==amiibo_game_count){if(game==AMIIBO_GAME_MAX)continue;strcpy(amiibo_games[game],name);__atomic_thread_fence(__ATOMIC_RELEASE);amiibo_game_count=game+1;}
        for(unsigned i=0;i<amiibo_count;i++)if(!strcmp(amiibo_entries[i].id,id))amiibo_entries[i].games[game/64]|=(uint64_t)1<<(game%64);
    }
    fclose(f);
}
bool amiibo_library_supports(unsigned index,int game) {
    return index<amiibo_count && (game<0 || ((unsigned)game<amiibo_game_count && (amiibo_entries[index].games[game/64]&((uint64_t)1<<(game%64)))));
}
void amiibo_library_load_favorites(const char *path) {
    FILE *f=fopen(path,"r");if(!f)return;
    char line[64];
    while(fgets(line,sizeof(line),f)) {
        line[strcspn(line,"\r\n")]=0;
        if(strlen(line)!=16)continue;
        for(unsigned i=0;i<16;i++)line[i]=(char)tolower((unsigned char)line[i]);
        for(unsigned i=0;i<amiibo_count;i++)if(!strcmp(amiibo_entries[i].id,line)){amiibo_entries[i].favorite=true;break;}
    }
    fclose(f);
}
void amiibo_library_save_favorites(const char *path) {
    FILE *f=fopen(path,"w");if(!f)return;
    for(unsigned i=0;i<amiibo_count;i++)if(amiibo_entries[i].favorite)fprintf(f,"%s\n",amiibo_entries[i].id);
    fclose(f);
}
bool amiibo_library_toggle_favorite(unsigned index) {
    if(index>=amiibo_count)return false;
    amiibo_entries[index].favorite=!amiibo_entries[index].favorite;
    return amiibo_entries[index].favorite;
}
unsigned amiibo_library_game_count_for(int game) {
    if(game<0)return amiibo_count;
    unsigned count=0;
    for(unsigned i=0;i<amiibo_count;i++)if(amiibo_library_supports(i,game))count++;
    return count;
}
