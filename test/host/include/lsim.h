#ifndef LSIM_H
#define LSIM_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint32_t TickType_t;
typedef long BaseType_t;
typedef unsigned long UBaseType_t;
#define pdFALSE 0
#define pdTRUE 1
#define pdPASS 1
#define pdFAIL 0
#define portMAX_DELAY ((TickType_t) 0xffffffffUL)
#define portTICK_PERIOD_MS 1
#define pdMS_TO_TICKS(ms) ((TickType_t) (ms))
typedef struct lsim_timer* TimerHandle_t;
typedef void (*TimerCallbackFunction_t)(TimerHandle_t);

extern uint32_t ls_now;
void ls_reset(void);
void ls_advance(uint32_t ms);
double ls_lit(void);               /* physical brightness 0..1 right now */
extern int ls_gpio_cfg_count, ls_ledc_chan_cfg_count, ls_ledc_timer_cfg_count;
extern int ls_timer_active(void);
extern int ls_gpio_hys;            /* extra gpio_config_t field as seen */
/* preemption hook: called at every output / timer call made from inside the timer callback */
extern void (*ls_preempt)(void);
extern int ls_in_timer_cb;
extern int ls_preempt_skip;
void ls_set_active_low(int al);
void ls_set_duty_full(uint32_t f);
#ifdef __cplusplus
}
#endif
#endif
