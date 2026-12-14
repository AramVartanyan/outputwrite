/*
 led_indicator — non-blocking single-LED status indicator
 Version: 1.8.0  (updated 2026-12-14)
 Created by Aram Vartanyan, (C) 2026
*/

#ifndef _LED_INDICATOR_H_
#define _LED_INDICATOR_H_

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LED_INDICATOR_VERSION "1.8.0"

/* Configuration passed at init. Nothing is read from Kconfig inside the
   library — each project supplies its own pins/options, so the module stays
   fully reusable. */
typedef struct {
    int      gpio;          /* LED GPIO number */
    bool     activeLow;     /* true: LED lights on LOW level (software inverted) */
    uint32_t freqHz;        /* PWM frequency; 0 -> 5000 Hz */
    uint8_t  ledcTimer;     /* LEDC timer index (0..3) */
    uint8_t  ledcChannel;   /* LEDC channel index */
    bool     gpioOnly;      /* true: drive the pin with plain GPIO (no PWM) —
                               on/off, blink and flash work identically at zero
                               recurring CPU cost; only breathing/partial
                               brightness are unavailable. Best for a secondary
                               status LED (see README.md). */
} LedConfig;

/* Initialize LEDC PWM + the indicator engine. LED starts OFF. */
esp_err_t ledInit(const LedConfig *cfg);

/* ---- persistent backgrounds (bool-controlled, mutually exclusive) ---- */

/* Steady base level. The application maps its own state -> on/off.
   Applied immediately when no breathing/blink/flash effect is running. */
void ledSteady(bool on);

/* Continuous breathing (smooth fade with a short rest at the dark bottom of
   each cycle), e.g. while the commissioning window is open. on=true replaces a
   running blink/heartbeat (it does not come back by itself). on=false ends a
   breathe and returns to the steady base level; it does nothing otherwise — a
   blink/heartbeat is stopped with its own call, and a running flash finishes
   (since 1.8.0; before, on=false also stopped a blink/heartbeat and could
   freeze a running flash). While breathing, blink/heartbeat/flash calls are
   ignored (breathing owns the LED). Requires a non-gpioOnly config for the
   fade; a gpioOnly LED degrades to an on/off square wave. */
void ledBreathe(bool on);

/* Continuous square on/off blink at `periodMs` half-period, until turned off
   — a persistent "busy" background (e.g. OTA in progress). Full bright <-> off
   (independent of the steady base). on=false returns to the steady base.
   Blink and heartbeat share one slot: on=true replaces a running heartbeat,
   on=false stops either of them. periodMs=0 -> 500 ms. */
void ledBlink(bool on, uint16_t periodMs);

/* Continuous "alive" heartbeat: a short pulse (80 ms) every 2 s, until turned
   off. The pulse is the OPPOSITE of the steady base, so one heartbeat works
   both ways: base off -> dark with a bright pulse; base on -> lit with a dark
   pulse. Set the base with ledSteady() before enabling. on=false returns to
   the steady base. */
void ledHeartbeat(bool on);

/* ---- transient effects (overlay the background, then return) ---- */

/* Blink `times` times, toggling around the current steady base
   (opposite-of-base -> base). `periodMs` is each half-phase (full blink =
   2 * periodMs). Non-blocking. Ignored while a continuous background
   (breathe/blink) is active, so it never disturbs them.
   times=0 -> ignored; periodMs=0 -> 60 ms. */
void ledFlash(uint8_t times, uint16_t periodMs);

/* Grouped/repeated blink, non-blocking: repeat `groups` times
   { `blinksPerGroup` blinks at `periodMs` half-phase; then a `gapMs` pause }.
   No pause after the last group. gapMs=0 -> groups run back-to-back.
   Same suppression-during-background rule as ledFlash. */
void ledFlashGroups(uint8_t groups, uint8_t blinksPerGroup, uint16_t periodMs, uint16_t gapMs);

/* Same as ledFlash() but BLOCKING (busy until done). Intended for
   terminal/pre-reboot paths (e.g. factory reset). Cancels a running flash;
   a breathe/blink/heartbeat goes on afterwards (since 1.8.0). */
void ledFlashBlocking(uint8_t times, uint16_t periodMs);

/* ---- Convenience wrappers: fixed patterns for a unified vocabulary across
   projects. Call the primitives above directly for custom counts/speeds. ---- */
void ledTxFlash(void);      /* comms activity:        1 blink (80 ms) */
void ledOtaStatus(bool on); /* OTA in progress:       continuous slow blink (500 ms) while on */
void ledOverheated(void);   /* over-temperature:      3x (2 blinks @100 ms, 200 ms gap) */
void ledResetNetwork(void); /* network reset:         3 fast blinks (80 ms) */
void ledNotifyFlash(void);  /* generic notification:  2 blinks (100 ms) — e.g. fabric removed */
void ledIdentify(void);     /* identify:              3x (2 blinks @200 ms, 300 ms gap) */
void ledResetOk(void);      /* factory reset accepted: 4 fast blinks (80 ms), BLOCKING */

#ifdef __cplusplus
}
#endif

#endif /* _LED_INDICATOR_H_ */
