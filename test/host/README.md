# Host test of led_indicator and outputwrite

The library sources are compiled **unchanged** with the host `gcc`, against a
small simulation of the ESP-IDF / FreeRTOS calls they use. No board and no
ESP-IDF installation are needed.

```sh
./run.sh                 # tests the library two levels up (this repository)
./run.sh path/to/lib     # tests another copy of the library
```

The script builds and runs three variants and returns non-zero on any failure:

| Build | Defines | What it covers |
|---|---|---|
| IDF 5.5 | `SIM_IDF_MAJOR=5`, `SIM_IDF_MINOR=5` | the LEDC re-route path (ESP-IDF >= 5.4), `esp_adc` helpers |
| IDF 5.3 | `SIM_IDF_MAJOR=5`, `SIM_IDF_MINOR=3` | the full LEDC re-configuration path, `esp_adc` helpers |
| ESP8266 | `CONFIG_IDF_TARGET_ESP8266` | the ESP8266_RTOS_SDK path (0..8196 duty scale, no ADC helpers) |

## The simulation (`lsim.c`, `include/`)

- **Virtual time** in 1 ms steps (`ls_advance`), `vTaskDelay` advances it.
- **One timer service task** with its command queue (length 10), as in
  FreeRTOS: expired timers run before queued commands; a command is dropped
  when the queue is full (the library always sends with a zero wait).
- **GPIO and LEDC** drive one simulated LED; `ls_lit()` returns its physical
  brightness (0..1), so the tests check what a person would see, not internal
  flags only.
- **Preemption hook:** a public call can be injected inside the timer
  callback at its k-th output / timer call, to test a call from another task
  that interrupts the callback at any point.
- `gpio_config_t` carries an extra field, as on chips with a GPIO hysteresis
  filter, to check that fields the helpers do not set reach `gpio_config()`
  as 0.

`test_led.c` includes `led_indicator.c` directly, so it can also look at the
internal state (`s`).

## What is checked

1. `ledInit`, `ledSteady`
2. `ledFlash`, `ledFlashGroups` and the fixed patterns: counts and timings
3. `ledHeartbeat`, `ledBlink`, `ledOtaStatus`
4. `ledBreathe`: full range, LEDC set-up and release
5. flashes ignored while a background runs
6. `ledSteady` during a flash
7. `ledBreathe(false)` ends only a breathe (1.8.0)
8. `ledFlashBlocking` / `ledResetOk`: the background goes on (1.8.0)
9. the usage rules of the README
10. the recommended `indication_set()` function through every change of state
11. typical call sequences (a pairing window, a removed pairing during a
    flash, a setup portal)
12. every public call preempting the timer callback at every point: no
    combination may leave the LED stuck or wrong at rest (a different phase of
    a running pattern is reported, not an error)
13. `outputwrite`: `ioInit` / `ioInitPdown`, `adcRead` logging, `OutputWrite`
