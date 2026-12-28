"""Check the factory layout against a synthetic Arduino build."""
import hashlib
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from tools import package_ota


def esp_image(payload):
    header = bytearray(24)
    header[0] = 0xe9
    header[3] = 0x4f
    header[12] = 9
    header[23] = 1
    image = header + payload
    return image + hashlib.sha256(image).digest()


def partition_table():
    rows = [
        (1, 2, 0x9000, 0x5000, b"nvs"),
        (1, 0, 0xe000, 0x2000, b"otadata"),
        (0, 16, 0x10000, 0x300000, b"app0"),
        (0, 17, 0x310000, 0x300000, b"app1"),
        (1, 129, 0x610000, 0x9e0000, b"ffat"),
        (1, 3, 0xff0000, 0x10000, b"coredump"),
    ]
    table = b"".join(struct.pack("<HBBII16sI", 0x50aa, *row, 0) for row in rows)
    checksum = b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(table).digest()
    return (table + checksum).ljust(3072, b"\xff")


class FactoryTests(unittest.TestCase):
    def test_validate_factory_image(self):
        boot = esp_image(b"bootloader")
        firmware = esp_image(b"Installed  1.2.3\0")
        table = partition_table()
        merged = bytearray(b"\xff") * 0x1000000
        merged[:len(boot)] = boot
        merged[0x8000:0x8c00] = table
        merged[0xe000:0xe004] = b"\x01\0\0\0"
        merged[0xe01c:0xe020] = bytes.fromhex("9a984347")
        merged[0xf000:0xf004] = bytes(4)
        merged[0x10000:0x10000 + len(firmware)] = firmware

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "build").mkdir()
            (root / "build/Herald.ino.bin").write_bytes(firmware)
            (root / "build/Herald.ino.bootloader.bin").write_bytes(boot)
            (root / "build/Herald.ino.partitions.bin").write_bytes(table)
            image = root / "build/Herald.ino.merged.bin"
            image.write_bytes(merged)
            with patch.object(package_ota, "Path", side_effect=lambda path: root / path):
                package_ota.package("1.2.3", factory_only=True)
                self.assertEqual((root / "build/factory_firmware.bin").read_bytes(), merged)
                with self.assertRaises(SystemExit):
                    package_ota.package("1.2.4", factory_only=True)
                for address in (0, 0x8000, 0x9000, 0xe000, 0x10000, 0x310000):
                    with self.subTest(address=hex(address)):
                        merged[address] ^= 1
                        image.write_bytes(merged)
                        with self.assertRaises(SystemExit):
                            package_ota.package("1.2.3", factory_only=True)
                        merged[address] ^= 1
