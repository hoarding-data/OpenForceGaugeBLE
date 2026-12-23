# Known issues

## Periodic stalls during high-rate BLE notification streaming

### Problem statement

After a client subscribes to the data characteristic and writes the one-byte
Start command (`65`) to the control characteristic, force notifications can
arrive smoothly for approximately 12 readings, pause for approximately one
second, and then continue. The behavior has been observed with at least three
BLE central devices, which makes a single nRF Connect display or receiving
device the unlikely sole cause.

The affected GATT endpoints are:

- data/notification characteristic:
  `7e4e1702-1ea6-40c9-9dcc-13d34ffead57`;
- control/write characteristic:
  `7e4e1703-1ea6-40c9-9dcc-13d34ffead57`;
- Start command: the single hexadecimal byte `65`.

The issue is most apparent when samples are produced near 80 samples per
second. Each sample is currently encoded as its own 10-byte notification. The
server removes one sample from its queue on each `poll()` call and immediately
calls `NimBLECharacteristic::notify()`. It does not pace notification attempts,
batch records, request or record connection parameters, or retain a packet for
retry when `notify()` fails.

The pinned NimBLE-Arduino 2.6.0 dependency configures the default MSYS packet
pool with 12 blocks. This is a shared pool, so 12 is not a guaranteed number of
application notifications, but its size closely matches the observed burst of
approximately 12 readings. A notification attempt can fail when NimBLE cannot
allocate or enqueue another packet. The server then increments
`notificationFailures` and `droppedSamples` and discards that sample.

Sustained production can exceed conservative BLE delivery capacity even when
the payload is small. For example, if a central negotiates a 15 ms connection
interval and only one notification is delivered per connection event, the
delivery rate is approximately 66.7 notifications per second. An 80 SPS
producer exceeds that rate by approximately 13.3 notifications per second. A
12-packet pool would hide that difference for roughly 0.9 seconds before
resource pressure becomes visible. The actual behavior varies because a
connection event may carry multiple packets and the MSYS pool is shared by
other BLE operations.

### Trace data

The following data distinguishes acquisition stalls, notification loss, and
receiver-side presentation delays:

- Bytes 6 through 9 of each 10-byte weight notification contain the
  little-endian, session-relative acquisition timestamp in microseconds.
  Consecutive 80 SPS samples normally differ by approximately 12,500
  microseconds.
- A timestamp jump near the visible pause duration indicates missing samples or
  an acquisition/firmware stall. Smooth timestamp increments delivered after a
  visible pause indicate delayed or batched presentation or transport.
- The serial `status` command reports `accepted`, `emitted`, `dropped`,
  `rejected`, `notify_fail`, and queue high-water counters. Increasing
  `notify_fail` or `dropped` values during a pause indicate transmitter-side
  resource pressure.
- The HX711 firmware reports its observed conversion rate every five seconds.
  A simultaneous conversion-rate drop points to the acquisition path rather
  than BLE notification transport.
- The negotiated connection interval, connection latency, and MTU are reported
  by the example `status` diagnostics as `interval`, `latency`, and `mtu`.
  `ServerStats` exposes the underlying values as `connectionIntervalUnits`
  (1.25 ms units), `connectionLatency`, and `attMtu`.

Relevant implementation locations are `src/ProgressorBleServer.cpp`,
`src/ProgressorCodec.cpp`, `examples/SimulatedForce/SimulatedForce.ino`, and
the pinned NimBLE-Arduino `src/nimconfig.h`.
