#!/usr/bin/env python3
"""Host tests of actual signed OTP journal reader, no hardware writes."""
from pathlib import Path
import subprocess
import tempfile

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
SRC=ROOT/'applications/services/weave'
MONO=ROOT/'lib/monocypher-4.0.3/src'
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'otp-anchor'
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror',
        '-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',
        '-I',str(SRC),'-I',str(MONO),'-I',str(MONO/'optional'),
        str(SRC/'weave_otp_anchor.c'),str(MONO/'monocypher.c'),
        str(MONO/'optional/monocypher-ed25519.c'),str(HERE/'test_otp_anchor.c'),
        '-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
