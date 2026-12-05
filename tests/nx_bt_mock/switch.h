#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
typedef uint32_t Result;
typedef uint64_t u64;
typedef struct { int active; } UartPortSession;
typedef struct { int active; } GpioPadSession;
typedef enum { GpioValue_Low, GpioValue_High } GpioValue;
typedef enum { GpioDirection_Input, GpioDirection_Output } GpioDirection;
enum { UartPort_Bluetooth=1, UartFlowControlMode_Hardware=1, SplConfigItem_HardwareType=5 };
#define R_SUCCEEDED(r) ((r)==0)
#define R_FAILED(r) ((r)!=0)
u64 armTicksToNs(u64); u64 armGetSystemTick(void); void svcSleepThread(int64_t);
bool hosversionAtLeast(unsigned,unsigned,unsigned);
Result uartInitialize(void); void uartExit(void);
Result uartHasPort(int,bool*); Result uartIsSupportedBaudRate(int,uint32_t,bool*);
Result uartIsSupportedFlowControlMode(int,int,bool*);
Result uartCreatePortSession(UartPortSession*); void uartPortSessionClose(UartPortSession*);
Result uartPortSessionOpenPort(UartPortSession*,bool*,int,uint32_t,int,uint32_t,bool,bool,bool,bool,void*,u64,void*,u64);
Result uartPortSessionSend(UartPortSession*,const void*,size_t,u64*);
Result uartPortSessionGetReadableLength(UartPortSession*,u64*);
Result uartPortSessionReceive(UartPortSession*,void*,size_t,u64*);
Result gpioInitialize(void); void gpioExit(void);
Result gpioOpenSession2(GpioPadSession*,uint32_t,uint32_t); void gpioPadClose(GpioPadSession*);
Result gpioPadGetDirection(GpioPadSession*,GpioDirection*);
Result gpioPadGetValue(GpioPadSession*,GpioValue*);
Result gpioPadSetValue(GpioPadSession*,GpioValue);
Result btdrvInitialize(void); void btdrvExit(void);
Result btdrvDisableBluetooth(void); Result btdrvEnableBluetooth(void);
Result splInitialize(void); void splExit(void); Result splGetConfig(int,u64*);
