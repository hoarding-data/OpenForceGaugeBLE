# SPDX-License-Identifier: Apache-2.0
import importlib.util
import struct
import sys
import unittest
from pathlib import Path


SCRIPT = Path(__file__).parents[2] / "tools" / "ble_smoke_test.py"
SPEC = importlib.util.spec_from_file_location("ble_smoke_test", SCRIPT)
module = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
sys.modules[SPEC.name] = module
SPEC.loader.exec_module(module)


class PacketTests(unittest.TestCase):
    def test_single_and_batched_weight(self):
        packet = bytes([1, 16]) + struct.pack("<fIfI", 10.0, 12500, -2.5, 25000)
        point = module.decode_data_point(packet)
        self.assertEqual(len(point.weights), 2)
        self.assertEqual(point.weights[0].timestamp_us, 12500)
        self.assertAlmostEqual(point.weights[1].kilograms_force, -2.5)

    def test_command_response(self):
        point = module.decode_data_point(b"\x00\x04\xe4\x0c\x00\x00")
        self.assertEqual(module.parse_uint(point.payload), 3300)

    def test_malformed_packets(self):
        with self.assertRaises(module.PacketError):
            module.decode_data_point(b"")
        with self.assertRaises(module.PacketError):
            module.decode_data_point(b"\x01\x08\x00")
        with self.assertRaises(module.PacketError):
            module.decode_data_point(b"\x01\x04" + struct.pack("<f", 1.0))
        with self.assertRaises(module.PacketError):
            module.decode_data_point(b"\x01\x08" + struct.pack("<fI", float("nan"), 0))

    def test_timestamp_unwrap(self):
        unwrap = module.TimestampUnwrapper()
        self.assertEqual(unwrap.add(0xFFFFFFF0), 0)
        self.assertEqual(unwrap.add(0xFFFFFFFF), 15)
        self.assertEqual(unwrap.add(0x00000004), 20)

    def test_small_out_of_order_does_not_look_like_wrap(self):
        unwrap = module.TimestampUnwrapper()
        unwrap.add(100)
        self.assertEqual(unwrap.add(90), -10)


if __name__ == "__main__":
    unittest.main()
