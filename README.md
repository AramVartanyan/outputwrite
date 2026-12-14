# outputwrite

GPIO / relay / ADC HAL helpers and a non-blocking status-LED indicator for
Espressif chips. Created by Aram Vartanyan.

| Module | Version | Purpose |
|---|---|---|
| `outputwrite.c/.h` | 1.1.1 | GPIO init (`ioInit`, `ioInitPdown`), input read, output write with software polarity (`OutputWrite`), ADC helpers |
| `led_indicator.c/.h` | 1.8.0 | Non-blocking single-LED indicator: GPIO on/off by default, LEDC PWM only for breathing (on-demand); steady base, breathe, blink, heartbeat, transient flashes, fixed patterns (`ledOtaStatus`, `ledIdentify`, ...) |

## Platform support

| Platform | outputwrite | led_indicator |
|---|---|---|
| ESP-IDF 5.x (ESP32 family) | full (incl. calibrated ADC via `esp_adc`) | full |
| ESP-IDF 4.x | full (legacy `esp_adc_cal`; builds again since 1.1.1) | full |
| ESP8266_RTOS_SDK v3.4 | GPIO part (ADC helpers compile out) | full, since 1.5.3 |

The version gating is automatic: `outputwrite.h` selects the ADC API by
`ESP_IDF_VERSION` (the ESP8266 SDK reports 3.4, so the ADC helpers are
excluded there — that chip's single TOUT ADC is read directly by the
application instead).

## ESP8266_RTOS_SDK notes

- **Component dependencies differ.** The ESP8266 SDK has no separate
  `driver` / `esp_adc` components — the gpio/adc/ledc drivers live inside
  the `esp8266` component. `CMakeLists.txt` therefore registers the library
  per target:
  - `esp8266`: `REQUIRES esp8266 freertos`
  - otherwise: `REQUIRES driver esp_adc freertos`
- **LEDC:** the ESP8266 "ledc" driver is a software-PWM compatibility layer
  with an ESP32-like API, with three quirks handled in `led_indicator.c`:
  - `ledc_timer_config_t` has no `.clk_cfg` member (guarded with
    `#ifndef CONFIG_IDF_TARGET_ESP8266`);
  - the duty scale of `ledc_set_duty` is fixed at 0..8196 regardless of the
    configured resolution (the ESP32 uses timer-resolution units), so the
    engine rescales at its single write point (`LED_DRV_FULL`);
  - `ledc_channel_config` validates the initial `.duty` against the PWM
    period in MICROSECONDS (e.g. 200 at 5 kHz), so 0 is passed there and the
    real level is applied immediately afterwards through `ledc_set_duty`;
  - `ledc_fade_func_install()` is MANDATORY after the channel configuration:
    on this driver it is what actually initialises the underlying PWM object
    (`pwm_init`), and the first `ledc_set_duty` crashes (NULL dereference in
    `pwm_get_duty`) without it. On the ESP32 the call is optional and only
    enables hardware fades.
  - the driver's period is `1e6 / freq_hz` units, so the PWM frequency also
    sets the duty resolution; the default is 1 kHz on the ESP8266 (1000
    units, and easy on the software-PWM ISR — the `led_dim` reference uses
    the same), vs 5 kHz on the ESP32.
  Init order (both platforms): `ledc_timer_config` -> `ledc_channel_config`
  -> `ledc_fade_func_install`, matching the `led_dim` reference.
- Keep this library **canonical**: it is shared between the ESP32 tree
  (`new_project/projects/common`) and the ESP8266 tree
  (`esp8266/project/common`). Platform differences are expressed as
  conditionals in the same files — never as diverging copies.

## led_indicator design

Framework-agnostic: the core knows nothing about Matter/HomeKit. The
application maps its own state to the neutral calls of the public API
(e.g. a Matter lock maps "unlocked" -> `ledSteady(true)`).

esp-idf 4.x and 5.x compatible: software polarity (`activeLow`) + software
breathing/blink ramps; only universal LEDC calls are used.

Concurrency: the FreeRTOS one-shot timer callback is the SOLE owner of the
live state machine. Public API functions only set the desired state and
(re)arm the timer — no mutex is used, so the shared timer-service task is
never blocked. Call the public API from a single context (the app task).

Naming: this library's own functions use CamelCase (`ledInit`, `ledFlash`,
...) to stand apart from the esp-idf lower_snake_case style.

Nothing is read from Kconfig inside the library: each project passes its
own pins/options via `LedConfig`, so the module stays fully reusable.

### Drive model

The LED is a plain **GPIO on/off** output by default. **LEDC PWM is used only
for `ledBreathe()`** — spun up on demand when breathing starts and torn back
down to GPIO (`ledc_stop` + pin reclaim) when it stops, so no PWM timer/ISR runs
outside the breathe window. Every other indication (steady, flash, blink,
heartbeat) is pure on/off.

Why it matters, especially on the ESP8266: the SDK's software PWM is
edge-scheduled — its timer ISR fires ~twice per period *regardless of duty
resolution*, and reschedules itself every period even at a static level. Keeping
PWM to the breathe window alone means a solid or blinking indicator costs only
the FreeRTOS software timer that toggles it (a few callbacks per second, none
while steady) — the indicator stays off the CPU budget of an accessory whose
main job is elsewhere (a window-cover motor, a lock).

`LedConfig.gpioOnly = true` forbids PWM entirely: `ledBreathe()` then degrades to
an on/off square wave instead of a smooth fade. Use it for a secondary indicator
that never needs to breathe. (Real dimming across the whole range belongs in a
lightbulb driver, not a status indicator.)

### Engines

Two internal engines; every public function is a thin wrapper over one of them:
- `start_flash()` — finite, transient pattern (N blinks, optionally grouped with
  a gap), then back to the background. Wrappers: `ledFlash`, `ledFlashGroups`,
  `ledTxFlash`, `ledOverheated`, `ledResetNetwork`, `ledNotifyFlash`,
  `ledIdentify`.
- `set_cycle()` — continuous pattern until stopped. Wrappers: `ledBlink`
  (full↔off, symmetric), `ledHeartbeat` (opposite-of-base pulse, 80/1920 ms),
  `ledOtaStatus` (a slow blink).

The persistent backgrounds — **steady**, **breathe**, **cycle** (blink/heartbeat)
— are mutually exclusive. Transient flashes overlay the steady base only and are
suppressed while a background runs. **While breathing, the library ignores
flash/cycle calls** (breathing owns the LED). `ledFlashBlocking` (wrapped by
`ledResetOk`) is the only blocking call — for terminal paths such as just before
a factory reset, where the pattern must complete before the reset call. Since
1.8.0 the background goes on after it.

## Usage rules (led_indicator 1.8.0)

The model: one **steady base** (`ledSteady`), at most one **background**
(breathe, heartbeat, or blink / `ledOtaStatus`) and short **flashes** over the
steady base (`ledFlash`, `ledFlashGroups`, `ledTxFlash`, `ledIdentify`, ...).

1. **Stop each background with its own call.** `ledBreathe(false)` ends only a
   breathe. A heartbeat is stopped with `ledHeartbeat(false)`, a blink with
   `ledBlink(false, 0)` / `ledOtaStatus(false)`. *Changed in 1.8.0:* before,
   `ledBreathe(false)` also stopped a heartbeat or blink.
2. **Heartbeat and blink share one slot.** `ledOtaStatus(true)` /
   `ledBlink(true, ...)` replace a running heartbeat, and `ledBlink(false, ...)`
   / `ledOtaStatus(false)` stop a heartbeat too. A heartbeat does not come back
   by itself after an OTA blink: start it again if it is still wanted.
3. **Breathe takes precedence.** `ledBreathe(true)` replaces a heartbeat or
   blink (they do not come back by themselves). `ledHeartbeat(true)` and
   `ledBlink(true, ...)` are ignored while breathing: end the breathe first.
4. **Flashes are not queued.** A flash requested while a breathe, heartbeat or
   blink runs is dropped.
5. **Start a background only on a change of state.** Calling
   `ledBreathe(true)` or `ledHeartbeat(true)` again restarts its cycle (a
   visible jump). Keep the current indication in the application and call the
   library only when it changes.
6. **`ledSteady()` can be called at any time.** It applies at once when nothing
   else runs, otherwise when the flash or background ends. The heartbeat pulse
   is the opposite of the base, so set the base before `ledHeartbeat(true)`.
7. **`ledFlashBlocking()` / `ledResetOk()` block the caller.** Meant for a
   confirmation just before a restart. They cancel a running flash; a
   background goes on afterwards (since 1.8.0).
8. **Not from an ISR.** Call the API from one task context (see Concurrency).
9. **`ledInit()` once per configuration.** `LedConfig` has no `onPercent`
   (removed in 1.7.0); "on" is full brightness. `gpioOnly = true` drives the
   pin as plain GPIO (breathe becomes an on/off square wave).

Recommended way to switch the indication:

```c
enum { IND_STEADY, IND_BREATHE, IND_HEARTBEAT };

static void indication_set(int target)
{
    static int current = -1;
    if (target == current) {
        return;                       /* rule 5 */
    }
    current = target;
    ledBreathe(false);                /* rule 1: stop every background */
    ledHeartbeat(false);              /* with its own call             */
    if (target == IND_BREATHE) {
        ledBreathe(true);
    } else if (target == IND_HEARTBEAT) {
        ledHeartbeat(true);
    }
}
/* The base is updated separately, on every change: ledSteady(on); */
```

**Upgrading from an older version:** look for every `ledBreathe(false)` that
is meant to stop a heartbeat or blink and add the matching stop call (or use
the function above). A project still on 1.0.x must also drop `.onPercent`
from its `LedConfig` initializer.

## Host test

`test/host/run.sh` compiles `led_indicator.c` and `outputwrite.c` unchanged
against a small simulation of the ESP-IDF / FreeRTOS calls (virtual time, one
timer service task with its command queue) and checks the LED level over time:
every public call, the usage rules above, a public call preempting the timer
callback at every step, and the GPIO / ADC helpers. Three builds: ESP-IDF 5.5
(LEDC re-route path), ESP-IDF 5.3 and ESP8266_RTOS_SDK. It needs only `gcc`
and runs in a few seconds; see `test/host/README.md`.

## Typical usage (window-cover firmware)

```c
LedConfig led_cfg = { .gpio = CONFIG_LED_GPIO, .activeLow = true };
ledInit(&led_cfg);
ledSteady(wifi_connected);      // WiFi status as the steady base
ledIdentify();                  // HomeKit identify
ledOtaStatus(true);             // OTA in progress (continuous slow blink)
ledFlashBlocking(3, 100);       // just before hap_reset_to_factory()
```

## Changelog

- **led_indicator 1.8.0** (2026-12-14):
  - `ledBreathe(false)` ends only a breathe. A running flash finishes and
    returns to the base; a blink / heartbeat goes on. Before, a call while a
    flash ran over the steady base stopped the timer half-way: the LED could
    stay lit over a dark base and ignore `ledSteady()` (or a heartbeat started
    right after never ran) until the next flash or background. **Behaviour
    change:** a heartbeat / blink is no longer stopped by `ledBreathe(false)`;
    stop it with `ledHeartbeat(false)` / `ledBlink(false, 0)` /
    `ledOtaStatus(false)` (see "Usage rules").
  - `ledFlashBlocking()` / `ledResetOk()`: the breathe / blink / heartbeat that
    ran before goes on afterwards. Before, it stayed frozen (timer stopped),
    which only mattered when no restart followed.
  - "Usage rules" section and a host test (`test/host`).
- **outputwrite 1.1.1** (2026-12-14):
  - `ioInit` / `ioInitPdown`: `gpio_config_t` is zero-initialised. A field
    the functions do not set held stack garbage: `hys_ctrl_mode` (GPIO
    hysteresis) on chips that have it — ESP32-C5, C61, H2, H21, P4 with
    ESP-IDF 5.x — and any field a later ESP-IDF adds. Now such fields keep the
    IDF defaults. No change on chips without extra fields (e.g. ESP32, C3,
    C6, ESP8266).
  - `adcRead` (ESP-IDF 5.x): the per-read raw / voltage lines are DEBUG
    instead of INFO.
  - ESP-IDF 4.x builds again: `adcCalibration()` returns
    `esp_adc_cal_characteristics_t *` (it returned a pointer from a function
    declared to return the struct), checks the allocation, and the missing
    FreeRTOS / `stdlib.h` includes are added; `CMakeLists.txt` requires
    `esp_adc_cal` instead of `esp_adc` on ESP-IDF 4.x. Checked by compiling
    against the ESP-IDF v4.4.8 headers.
  - `outputwrite.h`: the `adcCalibrationInit` example passes all five
    arguments; the ESP-IDF 4.x width constant is `ADC_WIDTH_BIT_12`;
    `adcRead` documents that it returns 0 without calibration.
- **led_indicator 1.7.1** (2026-12-01): no second LEDC pin reservation. From
  ESP-IDF 5.4 on, every `ledc_channel_config()` reserves the output pin, and
  the second breathe of a boot logged `W ledc: GPIO n is not usable, maybe
  conflict with others` (breathing itself was fine). On IDF >= 5.4 the LEDC
  timer and channel are now configured once per boot; a later `ledBreathe(true)`
  parks the channel at the OFF level (`ledc_stop`) and only routes the pin back
  to it (`esp_rom_gpio_connect_out_signal`, the same call the driver makes); the
  breathe's first `ledc_update_duty()` re-enables the output. A changed pin,
  timer, channel or frequency (`ledInit` called again with another config) still
  gets the full configuration. Older IDF releases and the ESP8266 SDK keep the
  previous code path unchanged. Public API, timings and patterns unchanged.
- **led_indicator 1.7.0** (2026-07-15): internal rearchitecture — public API and
  every blink pattern/timing unchanged. (1) **Drive model:** the LED is now plain
  GPIO on/off by default; **LEDC PWM is used only for `ledBreathe`**, spun up on
  demand and released back to GPIO (`ledc_stop` + pin reclaim) when breathing
  stops — no PWM timer/ISR runs outside the breathe window. A new `pwm_active`
  flag routes `apply_duty` (GPIO vs LEDC). (2) **Two engines, everything a thin
  wrapper:** `start_flash` (finite/transient) and the new `start_cycle`
  (continuous); `ledBlink`/`ledHeartbeat` are now wrappers of `start_cycle`, so
  the `BG_BLINK`/`BG_HEARTBEAT` background modes collapse into a single
  `BG_CYCLE`. `run_background()` is the single source of truth for "apply frame +
  (re)arm". (3) **State** consolidated from ~17 scattered file-scope statics into
  one `s` struct (enums right-sized to `uint8_t`). (4) **Constants:** the ~20
  per-pattern `#define`s (all coincidental duplicates) are gone — literals inline
  in the one-line wrappers; only the engine/computed constants remain. (5) **New
  guarantee:** while breathing, `ledBlink`/`ledFlash`/… calls are ignored
  (breathing owns the LED). (6) **Removed the unused `onPercent` `LedConfig`
  field** — nobody dimmed the steady LED; the "on" level and breathe peak are now
  always full scale. Projects that set `.onPercent` in their initializer must drop
  that line (it becomes a compile error — loud, not silent). **Requires hardware
  validation** — the ESP8266 LEDC teardown/re-init cycle is not yet bench-tested
  (ESP32 is routine).
- **led_indicator 1.6.4** (2026-07-15): `apply_duty` now skips the write when the
  driver duty is unchanged from the last one it pushed (`s_last_drv` cache). On
  the ESP8266 the `ledc` driver queues each duty update through a size-1 fade
  queue drained by a background task; two back-to-back identical writes at boot
  (`ledInit` OFF, then the breathe effect's first frame) raced and the second one
  logged `E ledc: xQueueSend err`. Skipping the redundant write removes that
  benign boot error and saves needless PWM churn on every SDK. `ledInit`
  invalidates the cache (`s_last_drv = 0xFFFFFFFF`) since it reconfigures the
  channel.
- **led_indicator 1.6.3** (2026-07-14): breathing slowed 2x (`BREATHE_PERIOD_MS`
  2500 -> 5000, ~5 s per breath) so it looks more natural; the tick rate is
  unchanged, so no extra load. Also silences the ESP8266 `ledc` driver's
  per-duty INFO spam ("ledc: channel_num ... step_duty ...") via
  `esp_log_level_set("ledc", ESP_LOG_WARN)` in `ledInit` — it flooded the
  console during breathing.
- **led_indicator 1.6.2** (2026-07-14): breathing now rests briefly at the dark
  bottom of each cycle (`BREATHE_BOTTOM_HOLD_MS`, 400 ms) so it reads like a
  real breath — inhale, exhale, pause. The lit top needs no dwell: the squared
  ramp is flat there, so the LED already lingers bright.
- **led_indicator 1.6.1** (2026-07-14): `ledInit` is safe to call more than
  once per boot (reuses the software timer) — e.g. a boot-time OTA indicator
  reconfigured for the main application afterwards.
- **led_indicator 1.6.0** (2026-07-14): `gpioOnly` mode — drive the pin with
  plain GPIO (no PWM, zero recurring ISR) for secondary status LEDs that only
  need on/off + blink/flash.
- **led_indicator 1.5.3** (2026-07-14): ESP8266 default PWM frequency 1 kHz
  (proven-stable per the `led_dim` reference; finer duty than 5 kHz).
- **led_indicator 1.5.2** (2026-07-14): ESP8266 boot-loop fix — mandatory
  `ledc_fade_func_install()` (it performs `pwm_init` on this driver).
- **led_indicator 1.5.1** (2026-07-14): ESP8266 duty-scale fix (0..8196
  driver scale; `ledc_channel_config` period-validation workaround).
- **led_indicator 1.5.0** (2026-07-14): ESP8266_RTOS_SDK v3.4 support
  (`.clk_cfg` guard); dual-target `CMakeLists.txt`.
- **led_indicator 1.4.0** (2026-06-29): framework-agnostic vocabulary,
  grouped flashes, heartbeat.
- **outputwrite 1.1.0** (2026-06-22): ADC helpers for ESP-IDF 5.x.
