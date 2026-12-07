"""Package the three validated P4 flash segments from ESP-IDF's build output."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile


FILES = {
    0x2000: ("bootloader/bootloader.bin", "bootloader.bin"),
    0x8000: ("partition_table/partition-table.bin", "partition-table.bin"),
    0x10000: ("airspace_personal.bin", "airspace_personal.bin"),
}


def package(build, output):
    flash = json.loads((build / "flasher_args.json").read_text())
    entries = {int(offset, 16): path for offset, path in flash["flash_files"].items()}
    if entries != {offset: source for offset, (source, _) in FILES.items()}:
        raise ValueError(f"Unexpected flash layout: {entries}")
    if flash["extra_esptool_args"]["chip"] != "esp32p4":
        raise ValueError("Expected ESP32-P4 build")
    payload = {dest: (build / src).read_bytes() for src, dest in FILES.values()}
    if any(not data or data[0] != 0xE9 for name, data in payload.items()
           if name != "partition-table.bin"):
        raise ValueError("Expected ESP app and bootloader image headers")
    if payload["partition-table.bin"][:2] != b"\xaa\x50":
        raise ValueError("Expected ESP partition table header")
    instructions = Path(__file__).with_name("README.md").read_bytes()
    hashes = "".join(
        f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in payload.items()
    )
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for name, data in payload.items():
            archive.writestr(name, data)
        archive.writestr("README.md", instructions)
        archive.writestr("SHA256SUMS", hashes)
    with zipfile.ZipFile(output) as archive:
        if archive.testzip():
            raise ValueError("ZIP verification failed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    package(args.build, args.output)
