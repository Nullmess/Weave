#!/usr/bin/env python3
"""Prepare an offline-authorized CPU1-only update; never program OTP or option bytes."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib

PAGE = 4096
BASE = 0x08000000
RELOCATED_BASE = 0x0800B000
RECOVERY_MAX = 0x2B000
VECTOR_WORDS = 79
MAGIC = b"WVBOOT1\0"
SPKI = bytes.fromhex("302a300506032b6570032100")


def digest(data):
    return hashlib.sha256(data).digest()


def firmware_image(dfu, base=BASE):
    # Match the on-device authenticated single-element CPU1 DFU subset.
    if len(dfu) < 11 + 274 + 8 + 8 + 16 or len(dfu) > 256 * PAGE + 309:
        raise ValueError("Invalid DFU length")
    if struct.unpack_from("<5sBIB", dfu) != (b"DfuSe", 1, len(dfu) - 16, 1):
        raise ValueError("Invalid DFU prefix")
    name, alt, _, _, target_len, elements = struct.unpack_from("<6sBI255sII", dfu, 11)
    if (name, alt, target_len, elements) != (b"Target", 0, len(dfu) - 16 - 285, 1):
        raise ValueError("Expected one CPU1 DFU target and element")
    address, size = struct.unpack_from("<II", dfu, 285)
    if address != base or not 8 <= size <= 0x08100000 - base or size != len(dfu) - 309:
        raise ValueError("Invalid CPU1 image address or length")
    if struct.unpack_from("<HHHH3sB", dfu, len(dfu)-16) != (0xffff, 0xdf11, 0x0483, 0x011a, b"UFD", 16):
        raise ValueError("Invalid DFU suffix")
    if zlib.crc32(dfu) != 0xffffffff:
        raise ValueError("Invalid DFU CRC")
    return dfu[293:-16]


def vectors_valid(image, base):
    if len(image) < VECTOR_WORDS * 4 + 2:
        return False
    words = struct.unpack_from(f"<{VECTOR_WORDS}I", image)
    if words[0] != 0x20030000 or not words[1]:
        return False
    return all(v == 0 or (v & 1 and base + VECTOR_WORDS * 4 <= (v & ~1) <= base + len(image) - 2) for v in words[1:])


def prepare(stage, dfu, version, scope, generation, key, record, first_stage=False):
    if not 1 <= generation <= 2**64-1 or len(scope) != 32:
        raise ValueError("Require a 32-byte scope and positive uint64 generation")
    if not re.fullmatch(r"[A-Za-z0-9._+-]{1,64}", version):
        raise ValueError("Invalid version")
    if stage.resolve().parent != dfu.resolve().parent or stage.resolve() == dfu.resolve() or stage.name.casefold() == dfu.name.casefold():
        raise ValueError("Stage and DFU must be distinct files in the same update directory")
    for path in (stage, dfu):
        if not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,63}", path.name) or path.name.endswith(".") or path.name.casefold() in ("weave.boot", "update.fuf"):
            raise ValueError("Invalid or reserved file name")
    stage_bytes = stage.read_bytes()
    if not 10 <= len(stage_bytes) <= (RECOVERY_MAX if first_stage else 0x30000 - 0x2000):
        raise ValueError("RAM stage exceeds the authenticated boot stack budget")
    sp, reset = struct.unpack_from("<II", stage_bytes)
    entry = reset & ~1
    if sp != 0x20030000 or not reset & 1 or not 0x20000008 <= entry <= 0x20000000 + len(stage_bytes) - 2:
        raise ValueError("Invalid RAM stage vectors")
    image = firmware_image(dfu.read_bytes(), RELOCATED_BASE if first_stage else BASE)
    if first_stage and (not vectors_valid(image, RELOCATED_BASE) or not vectors_valid(stage_bytes, 0x20000000)):
        raise ValueError("Invalid relocated firmware or RAM updater vectors")
    crc = struct.pack("<I", zlib.crc32(stage_bytes)).hex(" ").upper()
    manifest = ("Filetype: Flipper firmware upgrade configuration\nVersion: 2\n"
                f"Info: {version}\nTarget: 7\nLoader: {stage.name}\nLoader CRC: {crc}\n"
                f"Firmware: {dfu.name}\n").encode("ascii")
    table = (b"WVBOOT2\0" if first_stage else MAGIC) + digest(stage_bytes) + digest(manifest) + struct.pack("<I", len(image))
    table += b"".join(digest(image[i:i+PAGE]) for i in range(0, len(image), PAGE))
    public = subprocess.check_output(["openssl", "pkey", "-in", str(key), "-pubout", "-outform", "DER"])
    if len(public) != 44 or not public.startswith(SPKI):
        raise ValueError("Ed25519 private key required")
    signed = b"WVOTPA1\0" + scope + struct.pack("<Q", generation) + digest(table)
    with tempfile.TemporaryDirectory() as tmp:
        data = Path(tmp) / "message"
        data.write_bytes(signed)
        signature = subprocess.check_output(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", str(key), "-in", str(data)])
    if len(signature) != 64:
        raise ValueError("Unexpected signature length")
    directory = stage.resolve().parent
    outputs = {directory / "update.fuf": manifest, directory / "weave.boot": table, record.resolve(): signed + signature}
    if first_stage:
        # This is the exact on-Flash table layout: length LE + signed bytes.
        outputs[directory / "weave-installed-table.bin"] = struct.pack("<I", len(table)) + table
    if len(outputs) != (4 if first_stage else 3) or record.resolve().parent == directory:
        raise ValueError("Keep the OTP authorization record outside the update directory")
    # No silent overwrite; precheck all outputs and remove only files created by this run on failure.
    if any(p.exists() or p.is_symlink() for p in outputs):
        raise ValueError("Output already exists; use an empty destination for the new authorization")
    created = []
    try:
        for path, data in outputs.items():
            with path.open("xb") as f:
                created.append(path)
                f.write(data)
    except OSError:
        for path in created:
            path.unlink(missing_ok=True)
        raise
    return public[len(SPKI):]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--stage", type=Path, required=True)
    p.add_argument("--dfu", type=Path, required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--scope", required=True, help="Approved 32-byte OTP scope in hex")
    p.add_argument("--generation", type=int, required=True)
    p.add_argument("--key", type=Path, required=True, help="Offline Ed25519 PEM private key")
    p.add_argument("--record", type=Path, required=True, help="Output signed record outside the update directory")
    p.add_argument("--first-stage", action="store_true", help="Authorize relocated CPU1 image and UART-recoverable RAM stage")
    args = p.parse_args()
    try:
        public = prepare(args.stage, args.dfu, args.version, bytes.fromhex(args.scope), args.generation, args.key, args.record, args.first_stage)
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        p.exit(1, f"Authorization failed: {e}\n")
    print("Created CPU1 update manifest, page table and signed offline OTP record.")
    print(f"Ed25519 public key: {public.hex()}")
    print("No hardware was provisioned. A matching authorized record is required on the device.")


if __name__ == "__main__":
    main()
