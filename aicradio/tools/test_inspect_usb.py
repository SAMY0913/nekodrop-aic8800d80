"""Offline tests. Run python -B -m unittest discover -s aicradio/tools."""

import unittest

from inspect_usb import interfaces


def config(body, count=1):
    data = bytes.fromhex(body)
    return b"\x09\x02" + (9 + len(data)).to_bytes(2, "little") + bytes([count, 1, 0, 128, 50]) + data


WIFI = "09 04 02 00 03 ff ff ff 00"
PIPES = "07 05 01 02 00 02 00 07 05 81 02 00 02 00 07 05 02 02 00 02 00"


class TestConfiguration(unittest.TestCase):
    def test_wifi_only_and_alternate_settings(self):
        other = "09 04 00 00 01 e0 01 01 00 07 05 83 03 10 00 01"
        alt = "09 04 02 01 00 ff ff ff 00"
        first, second = interfaces(config(other + WIFI + "03 24 05" + PIPES + alt, 2))
        self.assertEqual(first["class_subclass_protocol"], "ff/ff/ff")
        self.assertEqual([(ep["address"], ep["direction"], ep["transfer"], ep["max_packet_bytes"])
                          for ep in first["endpoints"]],
                         [("0x01", "OUT", "bulk", 512), ("0x81", "IN", "bulk", 512),
                          ("0x02", "OUT", "bulk", 512)])
        self.assertEqual((second["alternate"], second["endpoints"]), (1, []))

    def test_invalid_or_incomplete(self):
        for data in (config(""), config(WIFI), config(WIFI + PIPES)[:-1],
                     config(WIFI + "00 05"), config(WIFI + "07 05 81"),
                     config("02 04"), config(WIFI + "02 05")):
            with self.subTest(data=data), self.assertRaises(ValueError):
                interfaces(data)
