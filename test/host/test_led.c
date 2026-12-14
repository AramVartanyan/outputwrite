/*
 * Automated host test of led_indicator (and the GPIO part of outputwrite),
 * compiled unchanged against the simulation in lsim.c. led_indicator.c is
 * included here so the test can also look at its internal state.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "include/lsim.h"
#include LED_C          /* the library source, unchanged */
#include "outputwrite.h"

/* ---------- results ---------- */
static int s_pass, s_fail;
static void check(int ok, const char* name) { printf("  %s  %s\n", ok ? "PASS   " : "FAIL   ", name); ok ? s_pass++ : s_fail++; }

/* ---------- LED trace ---------- */
typedef struct { uint32_t t; int lit; } edge_t;
static edge_t s_e[4096];
static int s_ne;
static int s_lastLit;
static void trace_start(void) { s_ne = 0; s_lastLit = ls_lit() > 0.5; }
static void trace(uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) {
        int l = ls_lit() > 0.5;      /* sample first: an edge made by a call is seen at its own time */
        if (l != s_lastLit && s_ne < 4096) { s_e[s_ne].t = ls_now; s_e[s_ne].lit = l; s_ne++; }
        s_lastLit = l;
        ls_advance(1);
    }
}
static int pulses(int lit) { int n = 0; for (int i = 0; i < s_ne; i++) if (s_e[i].lit == lit) n++; return n; }
static void dump(void) { printf("      edges:"); for (int i = 0; i < s_ne && i < 24; i++) printf(" %s@%u", s_e[i].lit ? "on" : "off", s_e[i].t); printf("\n"); }

static const LedConfig kCfg = { .gpio = 15, .activeLow = true, .freqHz = 5000, .ledcTimer = 0, .ledcChannel = 0, .gpioOnly = false };
static void fresh(void)
{
    ls_reset();
    memset(&s, 0, sizeof s);
    ledInit(&kCfg);
    ls_advance(5);
}

/* ================= normal use ================= */
static void t_init_steady(void)
{
    printf("\n[1] ledInit, ledSteady\n");
    fresh();
    check(ls_lit() < 0.5 && !ls_timer_active(), "after init: dark, no timer running");
    ledSteady(true); ls_advance(5);
    check(ls_lit() > 0.5, "ledSteady(true): lit");
    ledSteady(false); ls_advance(5);
    check(ls_lit() < 0.5 && !ls_timer_active(), "ledSteady(false): dark, timer idle");
}

static void t_flash(void)
{
    printf("\n[2] ledFlash / ledFlashGroups / fixed patterns\n");
    fresh();
    uint32_t t0 = ls_now;
    trace_start(); ledFlash(3, 80); trace(1000);
    check(pulses(1) == 3 && s_e[0].t == t0 && s_e[1].t == t0 + 80 && s_e[5].t == t0 + 400 && ls_lit() < 0.5,
          "ledFlash(3, 80) on a dark base: 3 x 80 ms lit, back to dark");
    ledSteady(true); ls_advance(5);
    trace_start(); ledNotifyFlash(); trace(1000);
    check(pulses(0) == 2 && ls_lit() > 0.5, "ledNotifyFlash on a lit base: 2 dark dips, back to lit");
    ledSteady(false); ls_advance(5);
    t0 = ls_now;
    trace_start(); ledIdentify(); trace(4000);
    check(pulses(1) == 6 && s_e[2].t - t0 == 400 && s_e[4].t - t0 == 1100 && s_e[11].t - t0 == 2800 && ls_lit() < 0.5,
          "ledIdentify: 3 groups x 2 blinks (200 ms), 300 ms gaps, 3.0 s, back to base");
    if (!(pulses(1) == 6)) dump();
    trace_start(); ledResetNetwork(); trace(1000);
    check(pulses(1) == 3, "ledResetNetwork: 3 blinks");
    trace_start(); ledOverheated(); trace(3000);
    check(pulses(1) == 6, "ledOverheated: 3 groups x 2 blinks");
    trace_start(); ledTxFlash(); trace(500);
    check(pulses(1) == 1, "ledTxFlash: 1 blink");
    check(!ls_timer_active(), "after the flashes the timer is idle");
}

static void t_heartbeat_blink(void)
{
    printf("\n[3] ledHeartbeat / ledBlink / ledOtaStatus\n");
    fresh();
    trace_start(); ledHeartbeat(true); trace(10000);
    check(pulses(1) == 5 && s_e[1].t - s_e[0].t == 80, "heartbeat on a dark base: an 80 ms pulse every 2 s");
    ledHeartbeat(false); ls_advance(5);
    check(ls_lit() < 0.5 && !ls_timer_active(), "heartbeat off: back to the dark base");
    ledSteady(true); ls_advance(5);
    trace_start(); ledHeartbeat(true); trace(6200);
    check(pulses(0) == 4 && ls_lit() > 0.5, "heartbeat on a lit base: an 80 ms dark dip every 2 s");
    ledHeartbeat(false); ledSteady(false); ls_advance(5);
    trace_start(); ledBlink(true, 500); trace(3000);
    check(pulses(1) == 3 && s_e[1].t - s_e[0].t == 500, "ledBlink(500): 500 ms on / 500 ms off");
    ledBlink(false, 0); ls_advance(5);
    ledSteady(true); ls_advance(5);
    trace_start(); ledOtaStatus(true); trace(3000);
    check(pulses(1) >= 2, "ledOtaStatus blinks full on / off also over a lit base");
    ledOtaStatus(false); ls_advance(5);
    check(ls_lit() > 0.5 && !ls_timer_active(), "blink off: back to the lit base");
}

static void t_breathe(void)
{
    printf("\n[4] ledBreathe\n");
    fresh();
    ledBreathe(true);
    double mn = 1, mx = 0;
    for (int i = 0; i < 5400; i++) { ls_advance(1); double l = ls_lit(); if (l < mn) mn = l; if (l > mx) mx = l; }
    check(ls_ledc_chan_cfg_count == 1, "LEDC set up on the first breathe");
    check(mn < 0.01 && mx > 0.99, "brightness goes from dark to full and back");
    ledBreathe(false); ls_advance(5);
    check(ls_lit() < 0.5 && !ls_timer_active(), "breathe off: back to GPIO, dark base, timer idle");
    ledBreathe(true); ls_advance(100); ledBreathe(false); ls_advance(5);
#if LED_LEDC_REROUTE
    check(ls_ledc_chan_cfg_count == 1, "second breathe re-routes the pin, no second ledc_channel_config (IDF >= 5.4)");
#else
    check(ls_ledc_chan_cfg_count == 2, "second breathe re-configures LEDC (IDF < 5.4 / ESP8266)");
#endif
    ledSteady(true); ls_advance(5);
    check(ls_lit() > 0.5, "steady works after breathing");
}

static void t_suppress(void)
{
    printf("\n[5] Flashes are ignored while breathe / blink / heartbeat own the LED\n");
    fresh();
    ledHeartbeat(true); ls_advance(100);
    trace_start(); ledFlash(3, 80); trace(1000);
    check(pulses(1) == 0, "ledFlash ignored during heartbeat (no extra pulse in 1 s)");
    ledHeartbeat(false);
    ledBreathe(true); ls_advance(50);
    ledFlash(3, 80); ls_advance(10);
    check(s.fx == FX_NONE, "ledFlash ignored during breathe");
}

static void t_steady_during_flash(void)
{
    printf("\n[6] ledSteady during a flash\n");
    fresh();
    ledFlash(3, 200); ls_advance(250);
    ledSteady(true); ls_advance(2000);
    check(ls_lit() > 0.5 && !ls_timer_active() && s.fx == FX_NONE, "the flash ends on the new base");
}

/* ================= since 1.8.0 ================= */
/* edge count and lit time over a window */
static int s_edges, s_litMs;
static void watch(uint32_t ms)
{
    int last = ls_lit() > 0.5; s_edges = 0; s_litMs = 0;
    for (uint32_t i = 0; i < ms; i++) {
        int l = ls_lit() > 0.5;
        if (l != last) s_edges++;
        last = l; s_litMs += l;
        ls_advance(1);
    }
}

static void t_breathe_off(void)
{
    printf("\n[7] ledBreathe(false) ends only a breathe\n");
    fresh();
    ledFlash(3, 200); ls_advance(250);
    ledBreathe(false); ls_advance(3000);
    check(s.fx == FX_NONE && !ls_timer_active() && ls_lit() < 0.5, "a running flash finishes and returns to the base");
    ledSteady(true); ls_advance(20);
    check(ls_lit() > 0.5, "...and ledSteady() works afterwards");
    fresh();
    ledSteady(true); ledFlash(2, 200); ls_advance(100);
    ledBreathe(false); ledHeartbeat(true);        /* switching to a heartbeat while a flash runs */
    ls_advance(2000); watch(8000);
    check(s_edges >= 6 && s_litMs > 7000, "a heartbeat started during a flash runs once the flash ends");
    fresh();
    ledHeartbeat(true); ls_advance(100);
    ledBreathe(false); watch(6000);
    check(s_edges >= 4, "a running heartbeat goes on (stopped only by ledHeartbeat(false))");
    ledHeartbeat(false); ls_advance(5);
    check(!ls_timer_active() && ls_lit() < 0.5, "ledHeartbeat(false) stops it");
    fresh();
    ledSteady(true); ledOtaStatus(true); ls_advance(1700);
    ledBreathe(false); watch(4000);
    check(s_edges >= 6, "a running blink (ledOtaStatus) goes on");
    fresh();
    ledSteady(false); ledBreathe(true); ls_advance(3000);
    ledBreathe(false); ls_advance(5);
    check(!s.pwm_active && !ls_timer_active() && ls_lit() < 0.5, "while breathing: back to GPIO, dark base, timer idle");
    ledBreathe(false); ls_advance(5);
    check(!ls_timer_active() && ls_lit() < 0.5, "a second ledBreathe(false) changes nothing");
}

static void t_flash_blocking(void)
{
    printf("\n[8] ledFlashBlocking / ledResetOk\n");
    fresh();
    ledFlashBlocking(4, 80);
    ls_advance(10);
    check(ls_lit() < 0.5 && !ls_timer_active(), "after the blocking flash: base level, timer idle");
    fresh();
    ledSteady(true); ledHeartbeat(true); ls_advance(3000);
    ledFlashBlocking(3, 100); watch(6000);
    check(s_edges >= 4, "a heartbeat goes on afterwards");
    fresh();
    ledSteady(false); ledBreathe(true); ls_advance(3000);
    ledFlashBlocking(2, 100); ls_advance(100);
    check(s.bg == BG_BREATHE && ls_timer_active(), "a breathe goes on afterwards");
    fresh();
    ledSteady(true); ledFlash(5, 200); ls_advance(300);
    ledResetOk(); watch(3000);
    check(s_edges == 0 && s_litMs == 3000 && s.fx == FX_NONE, "a running flash is cancelled, the base stays");
    ledSteady(false); ls_advance(20);
    check(ls_lit() < 0.5, "ledSteady() works afterwards");
    ledFlash(2, 100); watch(1000);
    check(s_litMs == 200, "ledFlash() works afterwards");
}

static void t_rules(void)
{
    printf("\n[9] Usage rules (README)\n");
    fresh();
    ledSteady(true); ledHeartbeat(true); ls_advance(3000);
    ledOtaStatus(true); ls_advance(1000);
    check(s.bg == BG_CYCLE && s.cycle_on_ms == 500 && s.cycle_off_ms == 500, "rule 2: ledOtaStatus(true) replaces a heartbeat");
    ledOtaStatus(false); watch(6000);
    check(s_edges == 0 && s_litMs == 6000, "rule 2: after ledOtaStatus(false) the heartbeat does not come back");
    fresh();
    ledSteady(true); ledHeartbeat(true); ls_advance(3000);
    ledBlink(false, 0); watch(6000);
    check(s_edges == 0, "rule 2: ledBlink(false) also stops a heartbeat");
    fresh();
    ledSteady(true); ledHeartbeat(true); ls_advance(3000);
    ledBreathe(true); ls_advance(3000);
    check(s.bg == BG_BREATHE, "rule 3: ledBreathe(true) replaces a heartbeat");
    ledBreathe(false); watch(6000);
    check(s_edges == 0 && s_litMs == 6000, "rule 3: after the breathe the heartbeat does not come back");
    fresh();
    ledBreathe(true); ls_advance(2000);
    ledHeartbeat(true); ledBlink(true, 300);
    check(s.bg == BG_BREATHE, "rule 3: heartbeat / blink are ignored while breathing");
    fresh();
    ledHeartbeat(true); ls_advance(4000);
    ledFlash(3, 100);
    check(s.fx == FX_NONE, "rule 4: a flash during a heartbeat is dropped");
    fresh();
    ledBreathe(true); ls_advance(2010);
    uint16_t phase = s.breathe_i;
    ledBreathe(true);
    check(phase != 0 && s.breathe_i == 0, "rule 5: a repeated ledBreathe(true) restarts the breath");
}

/* The function recommended in the README */
enum { IND_STEADY, IND_BREATHE, IND_HEARTBEAT };
static int s_current = -1;
static void indication_set(int target)
{
    if (target == s_current) {
        return;
    }
    s_current = target;
    ledBreathe(false);
    ledHeartbeat(false);
    if (target == IND_BREATHE) {
        ledBreathe(true);
    } else if (target == IND_HEARTBEAT) {
        ledHeartbeat(true);
    }
}

static void t_indication_set(void)
{
    printf("\n[10] The recommended indication_set(): every change, with a flash running at each switch to steady\n");
    fresh(); s_current = -1;
    static const int seq[] = { IND_HEARTBEAT, IND_BREATHE, IND_HEARTBEAT, IND_STEADY, IND_BREATHE, IND_STEADY, IND_HEARTBEAT, IND_STEADY };
    static const char* const name[] = { "steady", "breathe", "heartbeat" };
    ledSteady(true);
    for (size_t k = 0; k < sizeof seq / sizeof seq[0]; k++) {
        int target = seq[k];
        if (target == IND_STEADY) {
            ledFlash(2, 150); ls_advance(100);
        }
        indication_set(target);
        ls_advance(1500); watch(6000);
        char n[64];
        snprintf(n, sizeof n, "-> %s", name[target]);
        if (target == IND_STEADY) {
            check(s_edges == 0 && s_litMs == 6000, n);
        } else if (target == IND_HEARTBEAT) {
            check(s_edges == 6 && s_litMs > 5500, n);
        } else {
            check(s.bg == BG_BREATHE && ls_timer_active(), n);
        }
    }
}

static void t_sequences(void)
{
    printf("\n[11] Typical call sequences\n");
    /* a pairing window: breathe; commissioning complete, a comms flash, window closed */
    fresh();
    ledSteady(false); ledBreathe(true); ls_advance(3000);
    ledBreathe(false); ls_advance(200);
    ledTxFlash(); ls_advance(30);
    ledBreathe(false); ls_advance(500);
    ledSteady(false); ls_advance(20); watch(6000);
    check(s_edges == 0 && s_litMs == 0, "breathe -> off, a flash, a second off: the base follows ledSteady()");
    /* paired: steady; pairing removed during a flash -> heartbeat */
    fresh(); s_current = -1;
    ledSteady(true); indication_set(IND_STEADY); ls_advance(1000);
    ledFlash(2, 200); ls_advance(100);
    indication_set(IND_HEARTBEAT); ls_advance(2000); watch(8000);
    check(s_edges >= 6 && s_litMs > 7000, "steady -> heartbeat while a flash runs: the heartbeat starts after it");
    /* a setup portal: breathe, then stopped and the network status shown */
    fresh();
    ledSteady(false); ledBreathe(true); ls_advance(6000);
    ledBreathe(false); ls_advance(50);
    ledSteady(true); ls_advance(50); watch(6000);
    check(s_edges == 0 && s_litMs == 6000, "breathe -> off -> ledSteady(true): steady lit");
}

/* ---- a public call preempting the timer callback at every point ---- */
typedef struct { const char* name; void (*fn)(void); } call_t;
static void c_steady_on(void) { ledSteady(true); }
static void c_steady_off(void) { ledSteady(false); }
static void c_flash(void) { ledFlash(2, 100); }
static void c_hb_on(void) { ledHeartbeat(true); }
static void c_hb_off(void) { ledHeartbeat(false); }
static void c_br_on(void) { ledBreathe(true); }
static void c_br_off(void) { ledBreathe(false); }
static void c_blink_on(void) { ledBlink(true, 300); }
static const call_t kCalls[] = {
    { "ledSteady(on)", c_steady_on }, { "ledSteady(off)", c_steady_off }, { "ledFlash", c_flash },
    { "ledHeartbeat(on)", c_hb_on }, { "ledHeartbeat(off)", c_hb_off }, { "ledBreathe(on)", c_br_on },
    { "ledBreathe(off)", c_br_off }, { "ledBlink(on)", c_blink_on },
};
typedef struct { const char* name; void (*setup)(void); } scene_t;
static void sc_flash(void) { ledFlashGroups(3, 2, 100, 150); }
static void sc_flash_lit(void) { ledSteady(true); ledFlash(3, 100); }
static void sc_hb(void) { ledHeartbeat(true); }
static void sc_breathe(void) { ledBreathe(true); }
static void sc_blink(void) { ledBlink(true, 200); }
static const scene_t kScenes[] = {
    { "grouped flash", sc_flash }, { "flash on lit base", sc_flash_lit }, { "heartbeat", sc_hb },
    { "breathe", sc_breathe }, { "blink", sc_blink },
};
typedef struct { int bg, fx, timer, lit, base; } outcome_t;
static outcome_t settle(void)
{
    ls_advance(15000);
    outcome_t o = { s.bg, s.fx, ls_timer_active(), ls_lit() > 0.5, s.base_on };
    return o;
}
static int healthy(outcome_t o)
{
    if (o.fx != FX_NONE) return 0;                         /* a flash must always end */
    if (o.bg == BG_STEADY) return !o.timer && o.lit == o.base;
    return o.timer;                                        /* breathe / cycle keep running */
}
static void t_preempt(void)
{
    printf("\n[12] A public call preempting the timer callback (every scene x call x point)\n");
    int runs = 0, bad = 0, diff = 0;
    for (size_t si = 0; si < sizeof kScenes / sizeof kScenes[0]; si++) {
        for (size_t ci = 0; ci < sizeof kCalls / sizeof kCalls[0]; ci++) {
            for (int when = 30; when <= 330; when += 25) {         /* moment of the call */
                for (int k = 0; k < 4; k++) {                      /* point inside the callback */
                    /* reference: the call between two callbacks */
                    fresh(); kScenes[si].setup(); ls_advance((uint32_t) when);
                    kCalls[ci].fn();
                    outcome_t ref = settle();
                    /* preempted: the same call inside the next callback, at its k-th output/timer call */
                    fresh(); kScenes[si].setup(); ls_advance((uint32_t) when);
                    ls_preempt = kCalls[ci].fn; ls_preempt_skip = k;
                    ls_advance(400);
                    int fired = ls_preempt == NULL;
                    ls_preempt = NULL;
                    if (!fired) continue;
                    outcome_t got = settle();
                    runs++;
                    if (!healthy(got)) {
                        bad++;
                        if (bad <= 5) printf("      unhealthy: scene '%s', %s at %d ms, point %d -> bg=%d fx=%d timer=%d lit=%d base=%d\n",
                                             kScenes[si].name, kCalls[ci].name, when, k, got.bg, got.fx, got.timer, got.lit, got.base);
                    } else if (memcmp(&got, &ref, sizeof got) != 0) {
                        diff++;    /* e.g. the phase of a running pattern: not an error */
                    }
                }
            }
        }
    }
    printf("      runs %d: stuck / wrong at rest %d, healthy but a different end state %d\n", runs, bad, diff);
    check(runs > 500, "the preemption sweep ran");
    check(bad == 0, "no preempting call leaves the LED stuck or wrong at rest");
}

/* ---- outputwrite ---- */
static void dirty_stack(void) { volatile unsigned char j[512]; memset((void*) j, 0xA5, sizeof j); }
static void t_outputwrite(void)
{
    printf("\n[13] outputwrite\n");
    ls_reset();
    dirty_stack(); ioInit(5, true, false);
    int h1 = ls_gpio_hys;
    dirty_stack(); ioInitPdown(10, false, true);
    int h2 = ls_gpio_hys;
    check(h1 == 0 && h2 == 0, "ioInit / ioInitPdown: fields they do not set reach gpio_config() as 0 (IDF default)");
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
    adc_oneshot_unit_handle_t u; adc_cali_handle_t c;
    bool cal = adcCalibrationInit(ADC_UNIT_1, 3, 3, &u, &c);
    int before = ls_log_info;
    uint32_t mv = adcRead(u, 3, cal, c);
    printf("      adcRead -> %u mV\n", (unsigned) mv);
    check(ls_log_info - before == 0, "adcRead: no INFO log line per read");
    adcDeinit(u, cal, c);
#endif
    OutputWrite(true, 5, false);
    check(gpio_get_level(5) == 1, "OutputWrite(on) -> 1");
    OutputWrite(true, 5, true);
    check(gpio_get_level(5) == 0, "OutputWrite(on, reverse) -> 0");
}

int main(void)
{
    printf("led_indicator %s / outputwrite %s host test (sources compiled unchanged)\n",
           LED_INDICATOR_VERSION, OUTPUTWRITE_VERSION);
#ifdef CONFIG_IDF_TARGET_ESP8266
    ls_set_duty_full(8196);
#endif
    t_init_steady();
    t_flash();
    t_heartbeat_blink();
    t_breathe();
    t_suppress();
    t_steady_during_flash();
    t_breathe_off();
    t_flash_blocking();
    t_rules();
    t_indication_set();
    t_sequences();
    t_preempt();
    t_outputwrite();
    printf("\nResult: %d pass, %d fail\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
