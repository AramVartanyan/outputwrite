/*
 * Host simulation of the ESP-IDF / FreeRTOS pieces used by led_indicator and
 * outputwrite: GPIO output, LEDC (timer, channel, duty, stop, pin routing),
 * one FreeRTOS software timer served by a timer task through a command queue,
 * vTaskDelay, and the physical LED brightness that results.
 *
 * Timer model (FreeRTOS timers.c): every xTimerChangePeriod / xTimerStop is a
 * command queued to the timer task; ChangePeriod (re)starts the timer from the
 * time the command is processed; the timer task runs an expired timer first,
 * then reads a command. 1 tick = 1 ms.
 *
 * Preemption model: the main task (higher priority) can interrupt the timer
 * callback at any point. ls_preempt, when set, is called at every GPIO / LEDC /
 * timer call made from inside the callback -- the test uses it to run a public
 * LED function "in the middle" of the callback.
 */
#include <stdio.h>
#include <string.h>
#include "include/lsim.h"
#include "freertos/timers.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_rom_gpio.h"
#include "soc/ledc_periph.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali_scheme.h"

uint32_t ls_now;
int ls_gpio_cfg_count, ls_ledc_chan_cfg_count, ls_ledc_timer_cfg_count;
int ls_gpio_hys, ls_log_info, ls_in_timer_cb;
void (*ls_preempt)(void);
const ledc_signal_conn_t ledc_periph_signal[1] = { { 45 } };

/* ---------- the LED pin ---------- */
#define LED_PIN_ANY -1
static int s_activeLowGuess = 1;      /* the LED in the tests is active low */
static bool s_routedLedc;             /* pin driven by LEDC (else plain GPIO) */
static int s_gpioLevel = 1;
static uint32_t s_duty;               /* LEDC duty (driver units, 0..1024) */
static bool s_ledcRunning;
static uint32_t s_ledcIdle;
static uint32_t s_dutyFull = 1024;

void ls_set_active_low(int al) { s_activeLowGuess = al; }
void ls_set_duty_full(uint32_t f) { s_dutyFull = f; }

double ls_lit(void)
{
    double high;                        /* fraction of time the pin is HIGH */
    if (s_routedLedc) {
        high = s_ledcRunning ? (double) s_duty / s_dutyFull : (s_ledcIdle ? 1.0 : 0.0);
    } else {
        high = s_gpioLevel ? 1.0 : 0.0;
    }
    return s_activeLowGuess ? 1.0 - high : high;
}

int ls_preempt_skip;                  /* hooks inside callbacks to let pass before preempting */
static void maybe_preempt(void)
{
    if (ls_in_timer_cb && ls_preempt && ls_preempt_skip-- <= 0) {
        void (*p)(void) = ls_preempt;
        ls_preempt = NULL;              /* once */
        ls_in_timer_cb = 0;             /* the preempting task is not the timer task */
        p();
        ls_in_timer_cb = 1;
    }
}

esp_err_t gpio_config(const gpio_config_t* c)
{
    ls_gpio_cfg_count++;
    ls_gpio_hys = c->hys_ctrl_mode;
    if (c->mode == GPIO_MODE_OUTPUT) {
        s_routedLedc = false;           /* gpio_config hands the pin back to the GPIO matrix */
    }
    return ESP_OK;
}
esp_err_t gpio_set_level(gpio_num_t p, uint32_t l) { (void) p; maybe_preempt(); s_gpioLevel = l ? 1 : 0; return ESP_OK; }
int gpio_get_level(gpio_num_t p) { (void) p; return s_gpioLevel; }

esp_err_t ledc_timer_config(const ledc_timer_config_t* c) { (void) c; ls_ledc_timer_cfg_count++; return ESP_OK; }
esp_err_t ledc_channel_config(const ledc_channel_config_t* c)
{
    ls_ledc_chan_cfg_count++;
    s_routedLedc = true;
    s_duty = c->duty;
    s_ledcRunning = true;
    return ESP_OK;
}
static uint32_t s_pendingDuty;
esp_err_t ledc_set_duty(ledc_mode_t m, ledc_channel_t ch, uint32_t d) { (void) m; (void) ch; maybe_preempt(); s_pendingDuty = d; return ESP_OK; }
esp_err_t ledc_update_duty(ledc_mode_t m, ledc_channel_t ch) { (void) m; (void) ch; maybe_preempt(); s_duty = s_pendingDuty; s_ledcRunning = true; return ESP_OK; }
esp_err_t ledc_stop(ledc_mode_t m, ledc_channel_t ch, uint32_t idle) { (void) m; (void) ch; s_ledcRunning = false; s_ledcIdle = idle; return ESP_OK; }
esp_err_t ledc_fade_func_install(int f) { (void) f; return ESP_OK; }
void esp_rom_gpio_connect_out_signal(uint32_t g, uint32_t sig, bool a, bool b) { (void) g; (void) sig; (void) a; (void) b; s_routedLedc = true; }

/* ---------- the timer ---------- */
struct lsim_timer { TickType_t period; TimerCallbackFunction_t cb; bool active; uint32_t expiry; };
static struct lsim_timer s_t;
static bool s_tCreated;
enum { C_CHANGE, C_STOP };
typedef struct { int kind; TickType_t p; } cmd_t;
static cmd_t s_q[10];
static int s_qn;

int ls_timer_active(void) { return s_t.active; }

TimerHandle_t xTimerCreate(const char* n, TickType_t p, UBaseType_t ar, void* id, TimerCallbackFunction_t cb)
{
    (void) n; (void) ar; (void) id;
    s_t.period = p; s_t.cb = cb; s_t.active = false; s_tCreated = true;
    return &s_t;
}
static BaseType_t post(int kind, TickType_t p)
{
    maybe_preempt();
    if (s_qn == 10) {
        return pdFAIL;                  /* wait 0 everywhere in the library */
    }
    s_q[s_qn].kind = kind; s_q[s_qn].p = p; s_qn++;
    return pdPASS;
}
BaseType_t xTimerChangePeriod(TimerHandle_t t, TickType_t p, TickType_t w) { (void) t; (void) w; return post(C_CHANGE, p); }
BaseType_t xTimerStop(TimerHandle_t t, TickType_t w) { (void) t; (void) w; return post(C_STOP, 0); }

static void run_timer_task(void)
{
    if (ls_in_timer_cb) {
        return;
    }
    for (;;) {
        if (s_t.active && (int32_t) (s_t.expiry - ls_now) <= 0) {
            s_t.active = false;
            ls_in_timer_cb = 1;
            s_t.cb(&s_t);
            ls_in_timer_cb = 0;
            continue;
        }
        if (s_qn) {
            cmd_t c = s_q[0];
            memmove(s_q, s_q + 1, sizeof(cmd_t) * (size_t) (s_qn - 1));
            s_qn--;
            if (c.kind == C_CHANGE) { s_t.period = c.p; s_t.active = true; s_t.expiry = ls_now + c.p; }
            else { s_t.active = false; }
            continue;
        }
        break;
    }
}

void ls_advance(uint32_t ms)
{
    run_timer_task();
    for (uint32_t i = 0; i < ms; i++) {
        ls_now++;
        run_timer_task();
    }
}
void vTaskDelay(TickType_t t) { for (TickType_t i = 0; i < t; i++) { ls_now++; } }

void ls_reset(void)
{
    ls_now = 0;
    ls_gpio_cfg_count = ls_ledc_chan_cfg_count = ls_ledc_timer_cfg_count = 0;
    ls_log_info = 0;
    ls_preempt = NULL;
    ls_in_timer_cb = 0;
    s_qn = 0;
    s_t.active = false;
    s_routedLedc = false;
    s_gpioLevel = 1;
    s_duty = 0;
    s_ledcRunning = false;
}

/* ---------- ADC stubs (outputwrite) ---------- */
struct adc_unit { int x; };
struct adc_cali { int x; };
static struct adc_unit s_unit;
static struct adc_cali s_cali;
esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t* c, adc_oneshot_unit_handle_t* h) { (void) c; *h = &s_unit; return ESP_OK; }
esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t h, adc_channel_t ch, const adc_oneshot_chan_cfg_t* c) { (void) h; (void) ch; (void) c; return ESP_OK; }
esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t h, adc_channel_t ch, int* raw) { (void) h; (void) ch; *raw = 2048; return ESP_OK; }
esp_err_t adc_oneshot_del_unit(adc_oneshot_unit_handle_t h) { (void) h; return ESP_OK; }
esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t h, int raw, int* mv) { (void) h; *mv = raw / 2; return ESP_OK; }
esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t* c, adc_cali_handle_t* h) { (void) c; *h = &s_cali; return ESP_OK; }
esp_err_t adc_cali_delete_scheme_curve_fitting(adc_cali_handle_t h) { (void) h; return ESP_OK; }
