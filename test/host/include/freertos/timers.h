#pragma once
#include "lsim.h"
#ifdef __cplusplus
extern "C" {
#endif
TimerHandle_t xTimerCreate(const char* n, TickType_t p, UBaseType_t ar, void* id, TimerCallbackFunction_t cb);
BaseType_t xTimerChangePeriod(TimerHandle_t t, TickType_t p, TickType_t w);
BaseType_t xTimerStop(TimerHandle_t t, TickType_t w);
#ifdef __cplusplus
}
#endif
