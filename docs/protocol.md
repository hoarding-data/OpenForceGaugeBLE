# Progressor protocol profile

This file records the v0.1 interoperability decisions. The implementation is independent; no upstream application or firmware source is redistributed.

## Sources inspected on 2026-12-10

- [Official Progressor API](https://tindeq.com/progressor_api/), including all five embedded figures, plus its downloadable 2021 Python sample. The page has no source revision identifier. The sample has no stated redistribution license and is evidence only.
- BigBanger commit [`bca2b8dc008cdf97ff072d3ec6766b467f860852`](https://github.com/FilMarini/bigbanger/commit/bca2b8dc008cdf97ff072d3ec6766b467f860852), Apache-2.0.
- Crimpdeq firmware commit [`d171969dc83b8306a856871af882c49d1581544f`](https://github.com/crimpdeq/crimpdeq-firmware/commit/d171969dc83b8306a856871af882c49d1581544f), MIT OR Apache-2.0.
- Independent/archived client commit [`ec5a18aa8b73eeb5ca7e016b8481ef74f7fb59f6`](https://github.com/blims/Tindeq-Progressor-API/commit/ec5a18aa8b73eeb5ca7e016b8481ef74f7fb59f6); no repository license was found, so it is evidence only.

The official figures are normative for the published subset. BigBanger and Crimpdeq corroborate client behavior beyond that subset. Where widths differ, this project follows the engineering brief's compatibility target and documents the choice.

## GATT

| Item | UUID | Properties |
|---|---|---|
| Service | `7e4e1701-1ea6-40c9-9dcc-13d34ffead57` | primary, advertised |
| Data point | `7e4e1702-1ea6-40c9-9dcc-13d34ffead57` | notify + read |
| Control point | `7e4e1703-1ea6-40c9-9dcc-13d34ffead57` | write + write without response |

The official figure specifies notify-only data; read is the non-breaking reference behavior and returns the most recently sent value. The local name must begin with `Progressor`; the service is in advertising and the name may be carried by scan response.

## Commands

Parameterless commands are exactly one byte. Calibration point writes are five bytes: opcode `69` followed directly by a little-endian `float32` known mass in kilograms. Trailing data is malformed and ignored without a fabricated response.

| Opcode | Behavior | Response |
|---|---|---|
| `64` | Stop epoch, clear samples, invoke tare outside callback | none |
| `65` | Clear samples and start/reset epoch | none |
| `66` | Stop epoch and clear samples | none |
| `69 <float32_le kg>` | Stop epoch and collect a loaded calibration point | none |
| `6A` | Invoke the application calibration-save hook immediately | none |
| `6B` | Firmware/application version | `00 len UTF-8` |
| `6C` | Current error text | `00 len UTF-8`; empty means none |
| `6D` | Invoke clear-error hook; never erases calibration | none |
| `6E` | Stop and invoke shutdown hook; default examples do not power off | none |
| `6F` | Supply/battery millivolts | `00 04 uint32_le`; zero is documented USB/unavailable sentinel |
| `70` | Independent device ID | `00 08 uint64_le` |

`67`/`68` peak/RFD commands are recognized but unsupported. Unknown, malformed, and unsupported commands are safely ignored. The server does not advertise Nordic DFU.

The public API only documents battery, weight, and low-power response tags. Version/error/ID all use generic command response tag `00`, as corroborated by existing implementations; responses contain no request opcode, so clients must serialize queries.

## Weight packets

```text
01 08 <float32 kgf little-endian> <uint32 session_microseconds little-endian>
```

Only one record per notification is emitted. Example: 10.0 kgf at 12,500 us is `01 08 00 00 20 41 D4 30 00 00`. Host tests cover zero, positive, negative, fractional, maximum timestamp, and wrap. Internally the API uses signed newtons and converts by `kgf = N / 9.80665`. NaN and infinity are rejected.

The official response format permits a payload containing repeated eight-byte records; the diagnostic client decodes batching for independent-device testing, but the server does not batch in v0.1.
