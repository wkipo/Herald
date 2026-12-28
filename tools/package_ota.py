"""Stamp a Herald build, validate its USB image and sign the OTA application."""

import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


def parse_tag(tag):
    if not re.fullmatch(r"v(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}", tag):
        raise SystemExit("Expected a release tag like v1.2.3")
    numbers = tuple(map(int, tag[1:].split(".")))
    if max(numbers) > 65535:
        raise SystemExit("Each version component must fit in 16 bits")
    return numbers


def stamp(version):
    config = Path("ota_config.h")
    text, count = re.subn(
        r'^#define HERALD_VERSION "[0-9.]+"$', f'#define HERALD_VERSION "{version}"',
        config.read_text(), flags=re.MULTILINE,
    )
    if count != 1:
        raise SystemExit("Expected one HERALD_VERSION definition in ota_config.h")
    config.write_text(text)


def sign(payload):
    key = os.environ.pop("HERALD_SIGNING_KEY", "")
    if not key:
        raise SystemExit("Missing HERALD_SIGNING_KEY")
    with tempfile.TemporaryDirectory() as directory:
        private = Path(directory) / "signing.pem"
        private.write_text(key.strip() + "\n")
        signature = subprocess.run(
            ["openssl", "dgst", "-sha256", "-sign", str(private)],
            input=payload, capture_output=True, check=True,
        ).stdout
        if len(signature) != 256:
            raise SystemExit("Expected an RSA-2048 signature")
        signed = Path(directory) / "signature"
        signed.write_bytes(signature)
        subprocess.run(
            ["openssl", "dgst", "-sha256", "-verify", "ota_public.pem",
             "-signature", str(signed)], input=payload, check=True,
        )
    return base64.b64encode(signature).decode("ascii")


# Pinned Arduino ESP32 3.3.7 app3M_fat9M_16MB table and boot_app0.bin.
# Review these together with tools/build.sh when changing the board package.
PARTITIONS_SHA256 = "ace02503447d0f470692e65fa76002f2d77a92dc81cd3813d8aa66718d716da9"
BOOT_APP0_SHA256 = "f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0"
APP_OFFSET = 0x10000
SLOT_SIZE = 0x300000  # Both OTA slots in the verified table.


def validate_image(image, name, limit):
    if (not 56 <= len(image) <= limit or image[0] != 0xe9 or
            image[12:14] != b"\x09\x00" or image[3] >> 4 != 4 or
            image[23] != 1 or hashlib.sha256(image[:-32]).digest() != image[-32:]):
        raise SystemExit(f"Invalid or oversized ESP32-S3 16 MB {name}")


def factory_image(firmware, version):
    validate_image(firmware, "application", SLOT_SIZE)
    version_pattern = rb"(?<![0-9.])" + re.escape(version.encode("ascii")) + b"\0"
    if not re.search(version_pattern, firmware):
        raise SystemExit("Tag version missing from application. Stamp and rebuild first.")
    boot = Path("build/Herald.ino.bootloader.bin").read_bytes()
    validate_image(boot, "bootloader", 0x8000)
    table = Path("build/Herald.ino.partitions.bin").read_bytes()
    if hashlib.sha256(table).hexdigest() != PARTITIONS_SHA256:
        raise SystemExit("Expected the two-slot app3M_fat9M_16MB partition table")
    merged = Path("build/Herald.ino.merged.bin").read_bytes()
    if len(merged) != 0x1000000:
        raise SystemExit("Expected a complete 16 MiB factory image")
    ota_data = merged[0xe000:APP_OFFSET]
    if hashlib.sha256(ota_data).hexdigest() != BOOT_APP0_SHA256:
        raise SystemExit("Invalid OTA initialization data at 0xe000")

    # The entire remainder, including NVS and the second slot, must be erased.
    expected = bytearray(b"\xff") * len(merged)
    expected[:len(boot)] = boot
    expected[0x8000:0x8000 + len(table)] = table
    expected[0xe000:APP_OFFSET] = ota_data
    expected[APP_OFFSET:APP_OFFSET + len(firmware)] = firmware
    if merged != expected:
        raise SystemExit("Merged image differs from the build or contains unexpected data")
    return merged


def package(version, factory_only=False):
    firmware = Path("build/Herald.ino.bin").read_bytes()
    merged = factory_image(firmware, version)
    Path("build/factory_firmware.bin").write_bytes(merged)
    if factory_only:
        return
    digest = hashlib.sha256(firmware).hexdigest()
    payload = f"Herald-esp32s3-n16r8\n{version}\n{len(firmware)}\n{digest}\n".encode("ascii")
    manifest = {"version": version, "size": len(firmware), "sha256": digest,
                "signature": sign(payload)}
    Path("build/firmware.bin").write_bytes(firmware)
    Path("build/manifest.json").write_text(json.dumps(manifest, separators=(",", ":")) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("step", choices=["stamp", "factory", "package", "check"])
    parser.add_argument("tag")
    args = parser.parse_args()
    version = parse_tag(args.tag)
    if args.step == "stamp":
        stamp(args.tag[1:])
    elif args.step in ("factory", "package"):
        package(args.tag[1:], factory_only=args.step == "factory")
    else:
        for previous in Path("build/releases.txt").read_text().splitlines():
            if version <= parse_tag(previous):
                raise SystemExit(f"Release must be newer than {previous}")


if __name__ == "__main__":
    main()
