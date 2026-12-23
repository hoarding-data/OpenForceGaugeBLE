# Real PoC flash and acceptance test

Use the standalone Arduino sketch at
`examples/ESP32C3_HX711_Progressor_PoC/ESP32C3_HX711_Progressor_PoC.ino`.
It is a publishable sketch entry point, but it still depends on the reusable
OpenForceGaugeBLE library rather than duplicating the protocol implementation.

This is experimental measurement equipment. Use a rated bench fixture and safe
known weights, keep people and valuable equipment out of the load path, and do
not use the device as PPE, an anchor, or overload protection.

## 1. Inspect and wire

Confirm the exact ESP32-C3 board, HX711 breakout, load-cell datasheet, fixture
rating, and pin labels before powering anything. The sketch defaults are:

| ESP32-C3 | HX711 |
|---|---|
| 3.3 V | VCC |
| GND | GND |
| GPIO4 | DOUT/DT |
| GPIO5 | SCK/CLK |

Connect the bridge to E+/E- and channel A+/A- according to the load-cell and
breakout documentation. Do not assume wire colors. Use 3.3 V so DOUT cannot
drive an ESP32-C3 input above its supply. Check that GPIO4/5 do not conflict
with the exact board's boot, USB, LED, or other hardware; edit the two constants
near the top of the sketch if needed.

The HX711 RATE pin or solder jumper determines nominal 10 or 80 samples/second.
`EXPECTED_HX711_SPS` only labels diagnostics; it cannot change the hardware.

## 2. Install and flash

For Arduino IDE, install:

- Espressif Arduino-ESP32 4.0.0 and select the exact board, or `ESP32C3 Dev Module`
  only when its flash/USB settings match.
- This repository as an Arduino ZIP library.
- NimBLE-Arduino 2.6.0.
- HX711 by bogde 0.7.5.

Open the `.ino`, enable USB CDC on boot if the board menu requires it, select
the correct port, compile, and upload. Then open Serial Monitor at 115200 baud.

The equivalent pinned PlatformIO path is:

```sh
pio run -e esp32c3_hx711_standalone
pio run -e esp32c3_hx711_standalone -t upload
pio device monitor -b 115200
```

Expected first boot includes the pin mapping, a BLE-ready message, and either
`No valid NVS calibration` or `Validated calibration restored from NVS`.

## 3. Prove the sensor path before calibration

Enter `raw on`. With the fixture unloaded, confirm that finite raw counts arrive
and the five-second report measures approximately 10 or 80 SPS. Counts should
change consistently when a small safe load is applied and should not sit near
-8,388,608 or +8,388,607. Enter `status` to inspect health and counters.

If the sketch reports a data-ready timeout, stop and check power, ground, DOUT,
SCK, and the selected GPIOs. If it reports saturation, remove the load and check
bridge/excitation wiring. The firmware intentionally publishes no force while
uncalibrated or faulted.

## 4. Calibrate and verify persistence

With the fixture unloaded, enter:

```text
tare
```

Wait for 20 conversions. Apply an accurately known, safely supported mass and
enter its actual value in kilograms; for example, only if the reference really
is 4.53592 kg:

```text
calibrate 4.53592
status
```

Wait for collection to finish. The signed slope may be positive or negative;
that accommodates either load-cell polarity. Remove and reapply the reference.
The reported force should return near zero unloaded and near `mass_kg ×
9.80665` newtons loaded. Check at least three known loads across the intended
range; record error, repeatability, hysteresis, creep, and drift rather than
assuming scale-grade accuracy.

Only after those checks, persist it:

```text
save
```

Power-cycle the board. Confirm that the validated calibration is restored and
repeat zero/reference checks. A later `tare` changes only the active zero;
`reset-calibration` erases the saved model and disables force output.

## 5. Prove BLE behavior with a generic client

In nRF Connect or another GATT inspector, find `Progressor_DIY_PoC` and confirm:

- service `7e4e1701-1ea6-40c9-9dcc-13d34ffead57`;
- data characteristic `7e4e1702-1ea6-40c9-9dcc-13d34ffead57`, read/notify;
- control characteristic `7e4e1703-1ea6-40c9-9dcc-13d34ffead57`, write and
  write-without-response.

Subscribe to data, then write these single hexadecimal bytes to control:

| Hex | Expected result |
|---|---|
| `65` | Start: 10-byte measurement notifications begin |
| `66` | Stop: notifications cease |
| `64` | Tare: 20 unloaded conversions are collected; send Start afterward |
| `6B` | Firmware version response |
| `6C` | Current error-text response; empty means no error |
| `6D` | Invoke the clear-error hook; physical faults must still recover |
| `6E` | Stop and invoke shutdown; this PoC has no software power latch |
| `6F` | Battery/supply response; `0` mV means not instrumented on this PoC |
| `70` | Device ID response |

A measurement packet begins with `01 08`; its payload is little-endian float32
kilogram-force followed by a little-endian uint32 session timestamp in
microseconds. Confirm Stop produces no later samples, restart resets the session
timestamp, and ten connect/start/stop/disconnect cycles do not reset the board.

## 6. Run the diagnostic client

From a computer with BLE support:

```sh
python3 -m venv .venv
. .venv/bin/activate
python --version
python -m pip install --upgrade pip
python -m pip install -r tools/requirements.txt
python tools/ble_smoke_test.py \
  --name-prefix Progressor_DIY_PoC \
  --duration 30 \
  --tare-wait 3 \
  --csv poc-measurements.csv
```

Three seconds covers a 20-sample tare at nominal 10 SPS. One second is normally
enough at 80 SPS. Save the serial log and CSV with the board/module/load-cell
identifiers, firmware commit, binary checksum, client/OS versions, and date.
Python 3.9 installs Bleak 1.1.1 and binary-only PyObjC 11.1 wheels; Python 3.10
and newer install Bleak 3.1.0. Python 3.12 is recommended on macOS instead of
Apple/Xcode's aging system Python.

## 7. Fault and endurance checks

With no load applied, disconnect or power down the HX711. Confirm a timeout is
reported and no stale measurements are emitted. Restore it, clear the physical
fault, and send Start again. Finally, stream for at least ten minutes at the
intended rate and compare acquired, emitted, received, and dropped counts.

Passing this checklist verifies only the exact tested hardware/client setup.
Official mobile application compatibility remains unverified until separately
tested and recorded with the other validation evidence.
