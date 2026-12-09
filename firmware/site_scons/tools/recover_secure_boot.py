#!/usr/bin/env python3
"""Prepare the authorized recovery SD package and transmit its RAM stage.

Requires pyserial and a 3.3 V UART adapter. No OTP or option-byte writes.
The device independently authenticates the table and stage before execution.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import time

from sign_boot_update import firmware_image, vectors_valid, RELOCATED_BASE, RECOVERY_MAX, PAGE


def checked_package(directory):
    manifest = (directory / "update.fuf").read_bytes()
    table = (directory / "weave.boot").read_bytes()
    if not 76 <= len(table) <= 76 + 256 * 32 or table[:8] != b"WVBOOT2\0":
        raise ValueError("Expected a first-stage authorization table")
    if hashlib.sha256(manifest).digest() != table[40:72]:
        raise ValueError("Manifest digest mismatch")
    names = {}
    for line in manifest.decode("ascii").splitlines():
        field, sep, value = line.partition(": ")
        if not sep or field in names:
            raise ValueError("Invalid manifest")
        names[field] = value
    if set(names) != {"Filetype", "Version", "Info", "Target", "Loader", "Loader CRC", "Firmware"}:
        raise ValueError("Unexpected manifest fields")
    if (names["Filetype"], names["Version"], names["Target"]) != ("Flipper firmware upgrade configuration", "2", "7"):
        raise ValueError("Invalid manifest target")
    loader, firmware = names["Loader"], names["Firmware"]
    for name in (loader, firmware):
        if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,63}", name) or name.endswith("."):
            raise ValueError("Invalid package filename")
    if loader.casefold() == firmware.casefold() or any(n.casefold() in ("weave.boot", "update.fuf", "weave-installed-table.bin") for n in (loader, firmware)):
        raise ValueError("Overlapping or reserved package filename")
    stage = (directory / loader).read_bytes()
    dfu = (directory / firmware).read_bytes()
    image = firmware_image(dfu, RELOCATED_BASE)
    if not vectors_valid(stage, 0x20000000) or len(stage) > RECOVERY_MAX or hashlib.sha256(stage).digest() != table[8:40]:
        raise ValueError("Invalid recovery RAM stage")
    if not vectors_valid(image, RELOCATED_BASE) or struct.unpack_from("<I", table, 72)[0] != len(image):
        raise ValueError("Invalid installed firmware image")
    hashes = b"".join(hashlib.sha256(image[i:i+PAGE]).digest() for i in range(0, len(image), PAGE))
    if hashes != table[76:]:
        raise ValueError("Firmware page digest mismatch")
    return table, stage, {"update.fuf": manifest, "weave.boot": table, loader: stage, firmware: dfu}


def prepare_sd(root, files):
    if not root.is_dir():
        raise ValueError("SD root must be an existing directory")
    pointer = root / ".fupdate"
    destination = root / "weave-recovery"
    if pointer.exists() or pointer.is_symlink() or destination.exists() or destination.is_symlink():
        raise ValueError("Existing recovery package or update pointer; back it up before retrying")
    destination.mkdir()
    created = []
    try:
        for name, data in files.items():
            path = destination / name
            with path.open("xb") as f:
                created.append(path)
                f.write(data)
        with pointer.open("xb") as f:
            created.append(pointer)
            f.write(b"/ext/weave-recovery/update.fuf")
    except OSError:
        for path in created:
            path.unlink(missing_ok=True)
        destination.rmdir()
        raise


def transmit(port, table, stage):
    try:
        import serial
    except ImportError as e:
        raise ValueError("Install pyserial for UART recovery") from e
    with serial.Serial(port, 115200, timeout=0.25, write_timeout=30) as link:
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            if link.read(1) == b"R":
                break
        else:
            raise ValueError("First-stage recovery did not report READY")
        def send_and_ack(data):
            if link.write(data) != len(data):
                raise ValueError("Short UART write")
            link.flush()
            deadline = time.monotonic() + 60
            while time.monotonic() < deadline:
                reply = link.read(1)
                if reply == b"\x06":
                    return
                if reply in (b"\x15", b"R"):
                    raise ValueError("Device rejected recovery input; restart transmission")
            raise ValueError("Recovery acknowledgment timeout")
        send_and_ack(b"WVRCV2\0\0" + struct.pack("<II", len(table), len(stage)))
        send_and_ack(table)
        send_and_ack(stage)
    print("RAM updater acknowledged. Check the device's update result; Flash programming has not been confirmed by UART.")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--package", required=True, type=Path)
    group = p.add_mutually_exclusive_group(required=True)
    group.add_argument("--sd-root", type=Path, help="Prepare SD card before inserting it in the device")
    group.add_argument("--port", help="UART port after inserting the prepared SD card")
    a = p.parse_args()
    try:
        table, stage, files = checked_package(a.package)
        if a.sd_root is not None:
            prepare_sd(a.sd_root, files)
            print("SD recovery package prepared. The matching generation must already be authorized in OTP.")
        else:
            transmit(a.port, table, stage)
    except (OSError, ValueError) as e:
        p.exit(1, f"Recovery failed: {e}\n")


if __name__ == "__main__":
    main()
