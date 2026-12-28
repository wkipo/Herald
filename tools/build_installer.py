"""Stage the installer with the exact factory image for this tag."""
import argparse
import json
from pathlib import Path
import shutil

from package_ota import parse_tag


def build_site(tag):
    parse_tag(tag)
    site = Path("build/site")
    shutil.copytree("web", site, dirs_exist_ok=True)
    shutil.copyfile("LICENSE", site / "LICENSE")
    image = Path("build/factory_firmware.bin")
    shutil.copyfile(image, site / image.name)
    manifest = {
        "name": "Herald",
        "version": tag[1:],
        "new_install_prompt_erase": False,
        "builds": [{
            "chipFamily": "ESP32-S3",
            "parts": [{"path": image.name, "offset": 0}],
        }],
    }
    (site / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tag")
    build_site(parser.parse_args().tag)
