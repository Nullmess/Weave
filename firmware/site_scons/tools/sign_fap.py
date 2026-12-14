#!/usr/bin/env python3
"""Offline Ed25519 authorization for a trusted native FAP/plugin (OpenSSL 3)."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

MAGIC = b"WVFSIG1\0"
MAX_FILE = 512 * 1024
ED25519_SPKI = bytes.fromhex("302a300506032b6570032100")


def sign_fap(path: Path, key: Path) -> str:
    public = subprocess.check_output(["openssl", "pkey", "-in", str(key),
                                      "-pubout", "-outform", "DER"])
    if len(public) != 44 or not public.startswith(ED25519_SPKI):
        raise ValueError("An Ed25519 private key is required")
    with path.open("rb") as source:
        data = source.read(MAX_FILE + 1)
    if not 0 < len(data) <= MAX_FILE:
        raise ValueError("Native file must be between 1 byte and 512 KiB")
    message = MAGIC + hashlib.sha256(data).digest()
    with tempfile.TemporaryDirectory() as temp:
        payload = Path(temp) / "message"
        payload.write_bytes(message)
        signature = subprocess.check_output(["openssl", "pkeyutl", "-sign", "-rawin",
                                             "-inkey", str(key), "-in", str(payload)])
    if len(signature) != 64:
        raise ValueError("Unexpected Ed25519 signature size")
    sidecar = path.with_name(path.name + ".sig")
    # Jamais écraser une autorisation existante silencieusement
    with sidecar.open("xb") as dest:
        dest.write(message + signature)
    return public[len(ED25519_SPKI):].hex()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fap", type=Path)
    parser.add_argument("--key", required=True, type=Path,
                        help="Private Ed25519 PEM key kept by the offline signing owner")
    args = parser.parse_args()
    try:
        root = sign_fap(args.fap, args.key)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Signing failed: {error}\n")
    print(f"Created {args.fap}.sig")
    print(f"--extra-define=WEAVE_NATIVE_FAP_AUTH --extra-define=WEAVE_NATIVE_FAP_ROOT_HEX={root}")
    print(f"Protected MPU build: --extra-define=WEAVE_MPU_PRODUCTION --extra-define=WEAVE_NATIVE_FAP_ROOT_HEX={root}")


if __name__ == "__main__":
    main()
