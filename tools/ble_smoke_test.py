#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Discover, inspect, and log a Progressor-compatible BLE peripheral."""

from __future__ import annotations

import argparse
import asyncio
import csv
import math
import struct
import sys
import time
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Callable, Iterable, Optional

SERVICE_UUID = "7e4e1701-1ea6-40c9-9dcc-13d34ffead57"
DATA_UUID = "7e4e1702-1ea6-40c9-9dcc-13d34ffead57"
CONTROL_UUID = "7e4e1703-1ea6-40c9-9dcc-13d34ffead57"
STANDARD_GRAVITY = 9.80665

CMD_TARE = 0x64
CMD_START = 0x65
CMD_STOP = 0x66
CMD_VERSION = 0x6B
CMD_ERRORS = 0x6C
CMD_BATTERY = 0x6F
CMD_DEVICE_ID = 0x70


class PacketError(ValueError):
    """Raised when a notification is not a valid Progressor data point."""


@dataclass(frozen=True)
class WeightRecord:
    kilograms_force: float
    timestamp_us: int


@dataclass(frozen=True)
class DataPoint:
    tag: int
    payload: bytes
    weights: tuple[WeightRecord, ...] = ()


def decode_data_point(data: bytes) -> DataPoint:
    if len(data) < 2:
        raise PacketError("notification is shorter than the two-byte header")
    tag, payload_length = data[0], data[1]
    payload = data[2:]
    if len(payload) != payload_length:
        raise PacketError(
            f"length field says {payload_length}, received {len(payload)} payload bytes"
        )
    if tag != 0x01:
        return DataPoint(tag=tag, payload=payload)
    if payload_length == 0 or payload_length % 8:
        raise PacketError("weight payload must contain one or more eight-byte records")
    records = []
    for offset in range(0, payload_length, 8):
        kilograms_force, timestamp_us = struct.unpack_from("<fI", payload, offset)
        if not math.isfinite(kilograms_force):
            raise PacketError("weight is NaN or infinity")
        records.append(WeightRecord(kilograms_force, timestamp_us))
    return DataPoint(tag=tag, payload=payload, weights=tuple(records))


class TimestampUnwrapper:
    def __init__(self) -> None:
        self._previous: Optional[int] = None
        self._wraps = 0
        self._origin: Optional[int] = None

    def add(self, timestamp_us: int) -> int:
        if not 0 <= timestamp_us <= 0xFFFFFFFF:
            raise ValueError("timestamp is outside uint32")
        if (
            self._previous is not None
            and timestamp_us < self._previous
            and self._previous - timestamp_us > 0x80000000
        ):
            self._wraps += 1
        unwrapped = timestamp_us + (self._wraps << 32)
        if self._origin is None:
            self._origin = unwrapped
        self._previous = timestamp_us
        return unwrapped - self._origin


def parse_uint(payload: bytes) -> int:
    if not payload:
        raise PacketError("integer response is empty")
    return int.from_bytes(payload, "little", signed=False)


def parse_text(payload: bytes) -> str:
    return payload.decode("utf-8", errors="strict")


class Logger:
    fields = (
        "sample_index",
        "device_time_us",
        "elapsed_time_us",
        "force_N",
        "force_kgf",
        "host_receive_time_utc",
    )

    def __init__(self, output: Optional[Path]) -> None:
        self._file = output.open("w", newline="", encoding="utf-8") if output else None
        self._writer = csv.DictWriter(self._file, fieldnames=self.fields) if self._file else None
        if self._writer:
            self._writer.writeheader()
        self._unwrapper = TimestampUnwrapper()
        self.count = 0

    def write(self, record: WeightRecord) -> None:
        elapsed = self._unwrapper.add(record.timestamp_us)
        row = {
            "sample_index": self.count,
            "device_time_us": record.timestamp_us,
            "elapsed_time_us": elapsed,
            "force_N": f"{record.kilograms_force * STANDARD_GRAVITY:.7g}",
            "force_kgf": f"{record.kilograms_force:.7g}",
            "host_receive_time_utc": datetime.now(timezone.utc).isoformat(),
        }
        if self._writer:
            self._writer.writerow(row)
            self._file.flush()
        print(
            f"#{self.count:06d} device={record.timestamp_us:10d} us "
            f"elapsed={elapsed:12d} us force={record.kilograms_force:10.4f} kgf "
            f"({record.kilograms_force * STANDARD_GRAVITY:10.4f} N)"
        )
        self.count += 1

    def close(self) -> None:
        if self._file:
            self._file.close()


async def find_device(address: Optional[str], prefix: str, timeout: float) -> Any:
    from bleak import BleakScanner

    if address:
        device = await BleakScanner.find_device_by_address(address, timeout=timeout)
        if device is None:
            raise RuntimeError(f"no BLE device found for address/identifier {address!r}")
        return device

    def matches(device: Any, advertisement: Any) -> bool:
        name = advertisement.local_name or device.name or ""
        services = {value.lower() for value in advertisement.service_uuids or []}
        return name.startswith(prefix) or SERVICE_UUID in services

    device = await BleakScanner.find_device_by_filter(matches, timeout=timeout)
    if device is None:
        raise RuntimeError(
            f"no device advertising prefix {prefix!r} or Progressor service was found"
        )
    return device


class DiagnosticSession:
    def __init__(self, client: Any, logger: Logger) -> None:
        self.client = client
        self.logger = logger
        self.pending: Optional[asyncio.Future[bytes]] = None
        self.notification_errors = 0

    def notification(self, _sender: Any, raw: bytearray) -> None:
        try:
            point = decode_data_point(bytes(raw))
            if point.tag == 0x01:
                for record in point.weights:
                    self.logger.write(record)
            elif point.tag == 0x00 and self.pending and not self.pending.done():
                self.pending.set_result(point.payload)
            elif point.tag == 0x04:
                print("WARNING: peripheral reported low power", file=sys.stderr)
            else:
                print(f"unhandled notification tag=0x{point.tag:02X}: {point.payload.hex()}")
        except Exception as error:  # callback errors must remain visible
            self.notification_errors += 1
            print(f"invalid notification {bytes(raw).hex()}: {error}", file=sys.stderr)

    async def command(self, opcode: int) -> None:
        await self.client.write_gatt_char(CONTROL_UUID, bytes([opcode]), response=True)

    async def query(
        self, opcode: int, parser: Callable[[bytes], Any], timeout: float = 3.0
    ) -> Any:
        if self.pending is not None and not self.pending.done():
            raise RuntimeError("a metadata request is already pending")
        self.pending = asyncio.get_running_loop().create_future()
        try:
            await self.command(opcode)
            payload = await asyncio.wait_for(self.pending, timeout)
            return parser(payload)
        finally:
            self.pending = None


async def run(args: argparse.Namespace) -> None:
    from bleak import BleakClient

    device = await find_device(args.address, args.name_prefix, args.scan_timeout)
    print(f"Found {device.name or '<unnamed>'} ({device.address})")
    logger = Logger(args.csv)
    client = BleakClient(device, timeout=args.connect_timeout)
    session = DiagnosticSession(client, logger)
    notifying = False
    started = False
    try:
        await client.connect()
        print("Connected")
        service = client.services.get_service(SERVICE_UUID)
        if service is None:
            raise RuntimeError("connected device does not expose the Progressor service")
        service.get_characteristic(DATA_UUID)
        service.get_characteristic(CONTROL_UUID)
        await client.start_notify(DATA_UUID, session.notification)
        notifying = True

        version = await session.query(CMD_VERSION, parse_text)
        battery_mv = await session.query(CMD_BATTERY, parse_uint)
        errors = await session.query(CMD_ERRORS, parse_text)
        device_id = await session.query(CMD_DEVICE_ID, parse_uint)
        battery_text = "USB/unavailable sentinel" if battery_mv == 0 else f"{battery_mv} mV"
        print(f"Firmware: {version}")
        print(f"Device ID: 0x{device_id:X}")
        print(f"Supply/battery: {battery_text}")
        print(f"Device errors: {errors or '<none>'}")

        if not args.skip_tare:
            await session.command(CMD_TARE)
            await asyncio.sleep(args.tare_wait)
        await session.command(CMD_START)
        started = True
        print(f"Streaming for {args.duration:.3f} seconds; Ctrl-C is safe")
        await asyncio.sleep(args.duration)
    finally:
        if client.is_connected:
            if started:
                try:
                    await session.command(CMD_STOP)
                except Exception as error:
                    print(f"stop command failed during cleanup: {error}", file=sys.stderr)
            if notifying:
                try:
                    await client.stop_notify(DATA_UUID)
                except Exception as error:
                    print(f"unsubscribe failed during cleanup: {error}", file=sys.stderr)
            await client.disconnect()
        logger.close()
        print(
            f"Disconnected; samples={logger.count}, "
            f"invalid_notifications={session.notification_errors}"
        )


def parser() -> argparse.ArgumentParser:
    result = argparse.ArgumentParser(description=__doc__)
    selection = result.add_mutually_exclusive_group()
    selection.add_argument(
        "--address", help="BLE address or OS device identifier (UUID on macOS)"
    )
    selection.add_argument(
        "--name-prefix", default="Progressor", help="advertised-name prefix"
    )
    result.add_argument("--duration", type=float, default=10.0, help="stream seconds")
    result.add_argument("--csv", type=Path, help="write decoded samples to CSV")
    result.add_argument("--scan-timeout", type=float, default=10.0)
    result.add_argument("--connect-timeout", type=float, default=10.0)
    result.add_argument("--tare-wait", type=float, default=1.0)
    result.add_argument("--skip-tare", action="store_true")
    return result


def main(argv: Optional[Iterable[str]] = None) -> int:
    args = parser().parse_args(argv)
    if args.duration <= 0 or args.scan_timeout <= 0 or args.connect_timeout <= 0:
        parser().error("durations and timeouts must be positive")
    try:
        asyncio.run(run(args))
        return 0
    except KeyboardInterrupt:
        print("Interrupted", file=sys.stderr)
        return 130
    except Exception as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
