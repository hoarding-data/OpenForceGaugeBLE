# Calibration

The reference firmware uses a signed two-point line:

```text
countsPerNewton = (loadedCounts - unloadedCounts) / (knownMassKg * 9.80665)
forceN = (rawCounts - activeZeroCounts) / countsPerNewton
```

Signed slope supports reversed signal wiring. Near-zero slope, non-positive/non-finite mass, corrupt records, and non-finite results are rejected. Uncalibrated readings are never sent as force.

## Serial workflow

1. Warm up the electronics and establish a repeatable axial fixture.
2. Remove the applied load while retaining any fixture weight that should read zero.
3. Enter `tare` and wait for 20 fresh conversions.
4. Apply a safely supported known mass and enter `calibrate <mass_kg>`.
5. Wait for 20 fresh conversions, then use `status` to inspect signed slope and raw data.
6. Remove/reapply the mass and check behavior before entering `save`.

`save` writes a versioned NVS record containing calibration zero, slope, and checksum. Temporary taring changes only the active zero and is deliberately not persisted. `reset-calibration` clears the record and disables force output.

The same workflow is available over BLE: send Tare (`64`) unloaded, wait for the 20-conversion collection, apply the known load, then write `69` followed by the mass in kilograms as a little-endian `float32`. Save Calibration (`6A`) persists the current model immediately when no capture is active. If a tare or loaded-point capture is active, the HX711 applications defer the save until that capture finishes; repeated Save commands during the same capture are coalesced into one operation.

Remote tare uses the same 20-conversion non-blocking collection and ends the BLE measurement epoch. Send Start again after tare completes. During calibration or a sensor fault, the backend is marked unavailable and a new start is required after recovery.

The default stream is unfiltered calibrated data. Filtering can hide dynamics and must be added and validated at the acquisition layer, not the protocol layer. Do not claim RFD accuracy, precision from nominal ADC bits, or full-scale accuracy without measured bandwidth, noise, linearity, hysteresis, creep, temperature, and end-to-end timing.
