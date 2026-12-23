# OpenForceGaugeBLE

OpenForceGaugeBLE is a sensor-independent Arduino library that exposes an ESP32 as a Tindeq Progressor-compatible BLE force peripheral. It includes a deterministic simulated source, a non-blocking ESP32-C3/HX711 reference firmware, and a Python/Bleak diagnostic logger.

This is an independent interoperability project. It is not Tindeq firmware, is not endorsed by Tindeq, and does not implement signed Nordic DFU. The name and Apache-2.0 license are provisional until the repository owner approves them for publication.

> **Validation status:** the codec and state logic pass host tests, and all three firmware targets compile for `esp32-c3-devkitm-1` with the pinned toolchain. No firmware has been flashed in this repository, and physical BLE, HX711, or mobile-app compatibility has not been tested. Treat this as an unvalidated release candidate.

## What is implemented

- Progressor service plus notify/read data and write/write-without-response control characteristics.
- Tare, start, stop, add/save calibration, version, error text, clear errors, shutdown hook, battery/supply voltage, and independent device ID commands.
- Explicit little-endian single-sample packets (`float32 kgf`, `uint32` session microseconds) with newtons at the library boundary.
- Single-central lifecycle, CCCD subscription tracking, automatic re-advertising, fixed command/sample queues, and observable drop counters.
- A deterministic 80 SPS simulated example with no ADC dependency.
- HX711 data-ready polling, timeout/saturation handling, signed two-point calibration, temporary tare, NVS persistence, and serial/BLE calibration commands.
- A Bleak CLI that discovers, queries metadata, tares, streams, unwraps timestamps, writes CSV, stops, and disconnects in cleanup.

Peak/RFD modes, firmware update, multiple clients, and app workout logic are deliberately unsupported.

## Quick start: simulated source

Install Python 3, PlatformIO Core 6.2.0, then build:

```sh
python3 -m pip install platformio==6.2.0
pio run -e esp32c3_simulated
pio run -e esp32c3_simulated -t upload
pio device monitor -b 115200
```

The reference build target is the Espressif ESP32-C3-DevKitM-1. If your board differs, verify its flash, USB, and GPIO configuration before changing `board` in `platformio.ini`.

For Arduino IDE/CLI, install this repository as a ZIP library, install NimBLE-Arduino 2.6.0, then open `File > Examples > OpenForceGaugeBLE > SimulatedForce`. The HX711 example additionally requires bogde/HX711 0.7.5; it is intentionally not a dependency of the core library.

Run the diagnostic client from a BLE-capable host with Python 3.9 or newer;
Python 3.12 is recommended on macOS. The requirements select compatible Bleak
and binary-only PyObjC releases automatically:

```sh
python3 -m venv .venv
. .venv/bin/activate
python --version
python -m pip install --upgrade pip
pip install -r tools/requirements.txt
python tools/ble_smoke_test.py --name-prefix Progressor_DIY --duration 30 --csv measurements.csv
```

macOS commonly exposes a UUID instead of a BLE MAC; pass either with `--address`. Ctrl-C triggers best-effort stop/unsubscribe/disconnect cleanup.

## HX711 reference firmware

Default bench pins are DOUT=GPIO4 and SCK=GPIO5. Review [wiring and electrical constraints](docs/wiring.md), edit `GaugeConfig.h` for the actual board, then build with:

```sh
pio run -e esp32c3_hx711
pio run -e esp32c3_hx711 -t upload
```

At 115200 baud, with the fixture unloaded:

```text
tare
# wait for 20 conversions, then apply the known load
calibrate 4.53592
status
save
```

Calibration is not silently invented: force streaming remains disabled until a valid model is restored or created. `tare` is temporary; `save` persists only the calibration zero and signed slope. The HX711 breakout's physical RATE selection determines nominal 10 or 80 SPS—software cannot override a board hardwired for 10 SPS.

For a real PoC, the publishable single-sketch entry point is
[`ESP32C3_HX711_Progressor_PoC.ino`](examples/ESP32C3_HX711_Progressor_PoC/ESP32C3_HX711_Progressor_PoC.ino).
It uses GPIO4/5 by default, provides guided serial calibration, persists the
calibration to NVS, exposes sensor faults instead of publishing stale force,
and runs the same BLE protocol library. Build it with:

```sh
pio run -e esp32c3_hx711_standalone
pio run -e esp32c3_hx711_standalone -t upload
```

Follow the [real-PoC flash and acceptance test](docs/poc-test.md) before making
any hardware or app compatibility claim.

## Library API

```cpp
#include <OpenForceGaugeBLE.h>

openforcegauge::ProgressorBleServer server;
openforcegauge::DeviceInfo info;
info.firmwareVersion = "MyGauge/0.1.0";
info.deviceId = ESP.getEfuseMac();
server.begin("Progressor_MyGauge", info, &myCommandHandler);

void loop() {
  server.poll();
  if (server.streaming() && sensorHasSample()) {
    server.submitSample({forceNewtons, acquisitionTimestampUs});
  }
}
```

`begin()` copies the advertised version string. The command-handler object and provider context must outlive the server. BLE callbacks only enqueue bounded events; call `poll()` frequently from the application loop. `submitSample()` rejects non-finite readings and samples outside a live subscribed measurement epoch. `stats()` reports the current ATT MTU, connection latency, and connection interval in 1.25 ms units; these link fields are zero while disconnected.

## Verification

```sh
clang++ -std=c++11 -Wall -Wextra -Wpedantic -Werror \
  -fsanitize=address,undefined -fno-omit-frame-pointer -Isrc \
  src/CalibrationModel.cpp src/ProgressorCodec.cpp src/ProgressorSession.cpp \
  test/native/test_main.cpp -o /tmp/openforcegauge_tests
/tmp/openforcegauge_tests
python3 -m unittest discover -s test/python -v
pio run
```

See [validation status](docs/validation.md) for the exact verified/unverified
boundary before making any app claim.

## Documentation

- [Architecture and lifecycle](docs/architecture.md)
- [Protocol decisions and pinned upstream evidence](docs/protocol.md)
- [Known issues](docs/known-issues.md)
- [Wiring and electrical safety](docs/wiring.md)
- [Calibration workflow](docs/calibration.md)
- [Real-PoC flash and acceptance test](docs/poc-test.md)
- [Validation checklist](docs/validation.md)

## Safety

This is experimental measurement software, not PPE, a climbing anchor, a fall-arrest or overload-protection system, a medical device, or a certified scale. Software cannot establish a fixture's load rating. Use rated components in a safe benchtop setup, keep people out of the load path, avoid shock loading, and never validate unverified hardware by hanging a person from it.

## Contributing and license

See [CONTRIBUTING.md](CONTRIBUTING.md). Newly authored code is staged under the proposed Apache-2.0 terms; owner approval of the name, license, repository destination, and public visibility remains a publication gate. Third-party code is not vendored.
