#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
static const int open_notes[6]={40,45,50,55,59,64};
#define MAP_LIMIT 256
// Zero means muted. 1..22 encode the open string through fret 21.
typedef struct { uint8_t fret[6]; } Fingering;
typedef struct { uint64_t notes; Fingering shape; uint8_t mask; } FretRule;
typedef struct { int count; FretRule rule[MAP_LIMIT]; } FretMap;
static inline uint64_t shape_notes(Fingering shape){
    uint64_t notes=0;
    for(int i=0;i<6;i++)if(shape.fret[i]){
        if(shape.fret[i]>22)return 0;
        notes|=1ULL<<(open_notes[i]-40+shape.fret[i]-1);
    }
    return notes;
}
static inline int map_find(const FretMap *m,uint64_t notes){
    if(m)for(int i=0;i<m->count;i++)if(m->rule[i].notes==notes)return i;
    return -1;
}
static inline bool map_set(FretMap *m,Fingering shape,int mask){
    uint64_t notes=shape_notes(shape);
    if(!notes||__builtin_popcountll(notes)>5||mask<0||mask>31)return false;
    int i=map_find(m,notes);
    if(!mask){
        if(i<0)return false;
        m->count--;
        memmove(m->rule+i,m->rule+i+1,(m->count-i)*sizeof(FretRule));
        return true;
    }
    if(i<0){
        if(m->count==MAP_LIMIT)return false;
        i=m->count++;
    }
    m->rule[i]=(FretRule){notes,shape,mask};
    return true;
}
