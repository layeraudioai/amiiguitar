#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef uint32_t Result,u32;
typedef uint64_t u64;
typedef int Thread, Mutex, Service;
typedef enum {PcmFormat_Invalid,PcmFormat_Int16=2} PcmFormat;
typedef enum {AudioInState_Started,AudioInState_Stopped} AudioInState;
typedef struct AudioInBuffer {
    struct AudioInBuffer *next;
    void *buffer;
    u64 buffer_size,data_size,data_offset;
} AudioInBuffer;
#define R_FAILED(x) ((x)!=0)
#define R_SUCCEEDED(x) ((x)==0)
u64 armGetSystemTick(void);
u64 armTicksToNs(u64);
void svcSleepThread(int64_t);
void mutexInit(Mutex*);
void mutexLock(Mutex*);
void mutexUnlock(Mutex*);
Result threadCreate(Thread*,void (*)(void*),void*,void*,size_t,int,int);
Result threadStart(Thread*);
void threadWaitForExit(Thread*);
void threadClose(Thread*);
void serviceClose(Service*);
Service *audinGetServiceSession_AudioIn(void);
Result audinInitialize(void);
Result audinOpenAudioIn(const char*,char*,u32,u32,u32*,u32*,PcmFormat*,AudioInState*);
Result audinListAudioIns(char*,int,u32*);
Result audinAppendAudioInBuffer(AudioInBuffer*);
Result audinGetReleasedAudioInBuffer(AudioInBuffer**,u32*);
Result audinStartAudioIn(void);
Result audinStopAudioIn(void);
void audinExit(void);
u32 audinGetSampleRate(void);
u32 audinGetChannelCount(void);
PcmFormat audinGetPcmFormat(void);
Result audctlInitialize(void);
Result audctlSetInputTargetForceEnabled(bool enable);
void audctlExit(void);
