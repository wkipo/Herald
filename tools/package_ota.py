"""Stamp the firmware before compiling, then sign the resulting OTA application."""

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


def package(version):
    firmware = Path("build/Herald.ino.bin").read_bytes()
    if not firmware.startswith(b"\xe9") or len(firmware) > 0x300000:
        raise SystemExit("Invalid ESP application image or exceeds the 3 MiB OTA partition")
    digest = hashlib.sha256(firmware).hexdigest()
    payload = f"Herald-esp32s3-n16r8\n{version}\n{len(firmware)}\n{digest}\n".encode("ascii")
    manifest = {"version": version, "size": len(firmware), "sha256": digest,
                "signature": sign(payload)}
    Path("build/firmware.bin").write_bytes(firmware)
    Path("build/manifest.json").write_text(json.dumps(manifest, separators=(",", ":")) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("step", choices=["stamp", "package", "check"])
    parser.add_argument("tag")
    args = parser.parse_args()
    version = parse_tag(args.tag)
    if args.step == "stamp":
        stamp(args.tag[1:])
    elif args.step == "package":
        package(args.tag[1:])
    else:
        for previous in Path("build/releases.txt").read_text().splitlines():
            if version <= parse_tag(previous):
                raise SystemExit(f"Release must be newer than {previous}")


if __name__ == "__main__":
    main()
