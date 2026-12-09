#!/usr/bin/env python3
"""Exercise the actual local broker with bundled crypto, storage/peripheral doubles."""
from pathlib import Path
import os
import subprocess
import shutil
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
SRC = ROOT / 'applications/services/weave'
MBED = ROOT / 'lib/mbedtls'
MONO = ROOT / 'lib/monocypher-4.0.3/src'
with tempfile.TemporaryDirectory(prefix='weave-local-') as tmp:
    p = Path(tmp)
    # Test the bundled implementation, not a different system Mbed TLS ABI.
    build = Path(os.environ.get('WEAVE_TEST_MBED_BUILD', str(p/'mbed-cancel')))
    # Stage the very same tracked overlay used by the firmware build. Never
    # modify dependency sources in the checkout or shared download cache.
    build = build.resolve()
    staged = build.with_name(build.name + '-src')
    if not staged.exists():
        shutil.copytree(MBED, staged, ignore=shutil.ignore_patterns('.git'))
    for source in (ROOT / 'lib/weave_mbedtls').iterdir():
        shutil.copyfile(source, staged/'library'/source.name)
    subprocess.run(['cmake','-S',str(staged),'-B',str(build),'-DENABLE_PROGRAMS=OFF','-DENABLE_TESTING=OFF','-DCMAKE_BUILD_TYPE=Release',f'-DCMAKE_C_FLAGS=-DWEAVE_RESTRICTED_FAP -I"{SRC}"'],check=True,stdout=subprocess.DEVNULL)
    subprocess.run(['cmake','--build',str(build),'--target','mbedcrypto','-j4'],check=True,stdout=subprocess.DEVNULL)
    native=(SRC/'weave_security.c').read_text()
    helper=native[native.index('void weave_security_wipe('):native.index('/* Filename is SHA-256')]
    helper=helper.replace('furi_hal_random_fill_buf(out, (uint32_t)size);','if(RAND_bytes(out, (int)size)!=1) return false;')
    (p/'helper.c').write_text('#include "weave_security.h"\n#include <mbedtls/gcm.h>\n#include <openssl/rand.h>\n'+helper)
    exe=p/'test'
    subprocess.run(['gcc','-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-no-pie',
                    '-DWEAVE_RESTRICTED_FAP','-I',str(SRC),'-I',str(MBED/'include'),'-I',str(MONO),'-I',str(MONO/'optional'),
                    *map(str,[SRC/'weave_deferred.c',SRC/'weave_deferred_local.c',SRC/'weave_security_kdf.c',SRC/'weave_security_crypto.c',SRC/'weave_security_ed25519.c',MONO/'monocypher.c',MONO/'optional/monocypher-ed25519.c',p/'helper.c',HERE/'test_deferred_local.c',build/'library/libmbedcrypto.a']),'-lcrypto','-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
