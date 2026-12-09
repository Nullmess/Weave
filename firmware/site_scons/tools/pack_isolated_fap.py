#!/usr/bin/env python3
"""Add a WVI1 restricted Thumb PIC payload to a FAP container before signing."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile


def make_payload(code: bytes, ro: bytes, scratch: int, entry: int, capabilities=None) -> bytes:
    if not 2 <= len(code) <= 16384 or len(code) % 2:
        raise ValueError("Code must be 2..16384 bytes, halfword aligned")
    if not 0 <= entry <= len(code) - 2 or entry % 2:
        raise ValueError("Entry must be an even offset within the Thumb code")
    if len(ro) > 4096 or not 0 <= scratch <= 4096:
        raise ValueError("Read-only and scratch regions must each fit 4096 bytes")
    if capabilities is None:
        return struct.pack('<5I', 0x31495657, len(code), len(ro), scratch, entry) + code + ro
    if not 0 <= capabilities <= 4095:
        raise ValueError("Unknown capability bits")
    return struct.pack('<6I', 0x32495657, len(code), len(ro), scratch, entry, capabilities) + code + ro


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('template', type=Path, help='FAP ELF with compatible manifest and 512..8192-byte aligned stack')
    p.add_argument('code', type=Path, help='Raw Thumb PIC code, no relocations/imports')
    p.add_argument('output', type=Path)
    p.add_argument('--ro', type=Path)
    p.add_argument('--scratch', type=int, default=256)
    p.add_argument('--entry', type=int, default=0)
    p.add_argument('--capabilities', type=lambda v: int(v, 0), help='WVI2 signed mask: 1 SHA256, 2 HMAC, 4 HKDF, 8 network status, 16 HTTP, 32 sockets, 64 crypto, 128 vault, 256 keystore, 512 USB, 1024 BLE, 2048 NFC; omitted uses WVI1')
    p.add_argument('--objcopy', default='arm-none-eabi-objcopy')
    a = p.parse_args()
    if a.output.exists() or a.output.with_name(a.output.name + '.sig').exists():
        p.error('Output or its signature already exists')
    try:
        payload = make_payload(a.code.read_bytes(), a.ro.read_bytes() if a.ro else b'', a.scratch, a.entry, a.capabilities)
        with tempfile.TemporaryDirectory() as tmp:
            section = Path(tmp) / 'payload.bin'
            section.write_bytes(payload)
            subprocess.run([a.objcopy, '--add-section', f'.weaveiso={section}',
                '--set-section-flags', '.weaveiso=readonly,contents', str(a.template), str(a.output)], check=True)
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        p.exit(1, f'Packaging failed: {e}\n')
    print('Sign the resulting FAP using sign_fap.py. Only the restricted payload executes in WEAVE_RESTRICTED_FAP builds.')


if __name__ == '__main__':
    main()
