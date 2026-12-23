# Changelog

All notable changes will be documented here. The project follows semantic versioning after the first stable release.

## [Unreleased]

- Hardware BLE, HX711 timing/calibration, and application interoperability validation.
- Owner approval of project name, license, and publication destination.

## [0.2.0] - 2026-12-15

- Added BLE add-calibration-point and save-calibration command hooks, with the
  HX711 examples capturing the existing 20-sample loaded point and saving the
  current model to NVS.
- Deferred BLE calibration saves while HX711 calibration samples are being
  captured, coalescing repeated requests into one NVS write after capture.

## [0.1.1] - 2026-12-12

- Added negotiated connection interval, connection latency, and ATT MTU to
  server statistics and all example diagnostics.
- Added trace documentation for the observed high-rate notification stalls.
- No acquisition, calibration, command, packet-encoding, or notification-rate
  behavior was changed in this diagnostic release.

## [0.1.0-alpha.1] - 2026-12-10

- Added sensor-independent Progressor codec, session state, NimBLE server, and diagnostics.
- Added deterministic simulated-force, modular ESP32-C3/HX711, and publishable
  standalone real-PoC examples.
- Added signed two-point calibration with validated NVS records and temporary tare.
- Added Bleak smoke-test/CSV logger, native/Python tests, pinned PlatformIO builds, CI, and publication documentation.
- Added Python-version-aware Bleak pins so the diagnostic client remains
  installable on Python 3.9 as well as current Python releases.
