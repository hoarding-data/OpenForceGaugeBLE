# Validation status and manual plan

## Verified without hardware

Verified locally on 2026-12-10:

- C++ codec/session/calibration tests compiled with Apple Clang using `-Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined`; all tests passed.
- Five Python packet/timestamp tests passed on Python 3.9.6; CLI syntax/help compiled and ran.
- `esp32c3_simulated` compiled with PlatformIO 6.2.0, espressif32 9.0.0, Arduino-ESP32 4.0.0, NimBLE-Arduino 2.6.0. Size: 23,928 B RAM; 567,157 B flash.
- `esp32c3_hx711` compiled with the same stack plus bogde/HX711 0.7.5. Size: 24,708 B RAM; 596,075 B flash.
- `esp32c3_hx711_standalone`, the publishable real-PoC `.ino`, compiled with the same stack. Size: 24,724 B RAM; 596,629 B flash.

Dependency warnings were emitted from NimBLE-Arduino and HX711 sources; project sources compiled without reported warnings. A successful cross-compile does not establish radio, GPIO, timing, or sensor behavior.

## Not verified here

- Flash/boot/serial behavior on the exact ESP32-C3 board.
- Advertising contents, GATT discovery/properties, CCCD behavior, notification success, connection interval, congestion, and reconnect on physical BLE.
- Official or third-party mobile application behavior.
- HX711 electrical compatibility, physical RATE selection, measured sample rate/jitter, timeout/saturation recovery, calibration persistence, or load accuracy.
- Sustained throughput, loss counts, power behavior, timestamp correspondence to physical conversions, and 71.6-minute wrap over a link.

## Hardware checklist

- [ ] Inspect exact board, HX711 module, load cell, fixture ratings, and logic/supply compatibility.
- [ ] Flash simulated firmware; inspect GATT in nRF Connect and save evidence.
- [ ] Decode the deterministic 0–20 kgf raised-sine cycle with the Bleak CLI.
- [ ] Verify tare/start/stop, no post-stop notification, and fresh timestamps after restart.
- [ ] Complete 10 connect/start/stop/disconnect cycles without stale data or reset.
- [ ] Run a simulated timestamp wrap case or a session long enough to observe wrap.
- [ ] Wire HX711; record actual 10/80 SPS data-ready rate and jitter without duplicated samples.
- [ ] Disconnect DOUT or power the ADC off; verify no fake/stale force and clean recovery requiring Start.
- [ ] Calibrate with safe known loads; power-cycle and verify persisted calibration and temporary tare semantics.
- [ ] Load/unload at zero plus at least three points; record error, repeatability, hysteresis, creep, drift, and temperature.
- [ ] Run 10 minutes at the intended maximum rate; record acquired/emitted/received/drop counts and resets.
- [ ] Test each claimed app/platform/version separately and record the evidence.

Do not convert these proposed criteria into measured claims until the evidence is checked into a dated validation record.
