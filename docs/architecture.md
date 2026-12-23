# Architecture

The reusable library owns the Progressor codec, BLE service, session state, fixed-capacity event/sample queues, and diagnostics. It does not import HX711, read GPIO, store calibration, or decide sensor filtering.

```text
load cell -> acquisition/calibration -> ForceSample(newtons, acquiredAtUs)
                                      -> ProgressorBleServer -> NimBLE -> client
client control write -> bounded event queue -> poll() -> CommandHandler -> backend
```

`ProgressorCodec` and `ProgressorSession` have no Arduino/NimBLE dependency and are host-tested. `ProgressorBleServer` uses a private implementation so sensor-facing headers expose no NimBLE types. The example owns its sensor driver and NVS adapter.

## Lifecycle decisions

- One central is accepted. A second connection is disconnected.
- A start received after connect but before subscription is remembered. Streaming begins on notification subscription.
- Repeated start is safe and resets the measurement timestamp epoch.
- Stop, unsubscribe, disconnect, backend fault, and tare clear queued samples and terminate the epoch.
- After unsubscribe, fault recovery, or tare, the client must send a new start. Reconnect never replays a stale start.
- Tare during streaming intentionally stops streaming before invoking the backend. This prevents samples acquired under the old offset from entering the new epoch.
- Acquisition timestamps are converted to unsigned 32-bit session-relative microseconds. Wrap is modulo 2^32; the Python client unwraps normal wrap transitions.

BLE callbacks enqueue at most 16 events. The sampling path queues at most 16 samples and drops the newest sample on overflow. `ServerStats` exposes accepted/emitted/dropped/rejected counts, notification failures, queue high-water mark, command-event drops, and the current connection interval, connection latency, and ATT MTU. Link fields are zero while disconnected; the connection interval is reported in Bluetooth units of 1.25 ms. No BLE transport is lossless; clients should identify gaps from timestamps and compare counts during validation.

Metadata and measurements share the data point characteristic, matching the public interface. Metadata requests must therefore be serialized by clients. The diagnostic CLI does this explicitly.
