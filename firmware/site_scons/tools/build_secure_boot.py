#!/usr/bin/env python3
"""Build the independent STM32WB55 reset verifier; never program hardware."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1]
SRC = HERE / "secure_boot"
LIB = FW / "lib"
MONO = LIB / "monocypher-4.0.3" / "src"
OTP = FW / "applications/services/weave"
UPDATE = LIB / "update_util"


def initializer(value):
    return "{" + ",".join(f"0x{x:02x}" for x in value) + "}"


def build(output, root, scope, offset, size, compiler, objcopy):
    if len(root) != 32 or root in (bytes(32), b"\xff" * 32) or len(scope) != 32:
        raise ValueError("Explicit nonempty Ed25519 root and 32-byte scope required")
    if offset < 128 or offset % 8 or size < 144 or size % 144 or offset + size > 1024:
        raise ValueError("Explicit approved OTP window required")
    if output.exists():
        raise ValueError("Output directory already exists")
    clang = "clang" in Path(compiler).name
    flags = (["--target=arm-none-eabi"] if clang else []) + [
        "-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=soft", "-std=gnu11", "-Os", "-g",
        "-ffreestanding", "-fno-builtin", "-ffunction-sections", "-fdata-sections",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-DNDEBUG", "-DSTM32WB55xx",
        "-DWEAVE_BOOT_FIRST_STAGE=1", "-DWEAVE_BOOT_OTP_AUTHENTICATION=1",
        '-DMBEDTLS_CONFIG_FILE="boot_mbedtls_config.h"', "-Wall", "-Wextra",
    ]
    sources = [SRC / "boot_main.c", SRC / "boot_memory.c", UPDATE / "weave_boot_policy.c",
               UPDATE / "weave_boot_first_stage.c", OTP / "weave_otp_anchor.c",
               MONO / "monocypher.c", MONO / "optional/monocypher-ed25519.c",
               LIB / "mbedtls/library/sha256.c"]
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work / "boot_config.h").write_text(
            f"#define BOOT_ROOT_KEY {initializer(root)}\n#define BOOT_SCOPE {initializer(scope)}\n"
            f"#define BOOT_OTP_OFFSET {offset}U\n#define BOOT_OTP_SIZE {size}U\n")
        includes = [work, SRC / "include", LIB / "stm32wb_cmsis/Include", LIB / "cmsis_core",
                    LIB / "mbedtls/include", MONO, MONO / "optional", OTP, UPDATE]
        flags += ["-I" + str(p) for p in includes]
        objects = []
        for source in sources:
            obj = work / (source.stem + ".o")
            subprocess.run([compiler, *flags, "-c", str(source), "-o", str(obj)], check=True)
            objects.append(str(obj))
        elf = work / "weave-first-stage.elf"
        link = [compiler, *flags[:(1 if clang else 0)], "-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=soft",
                "-nostdlib", "-Wl,--gc-sections", f"-Wl,-T,{SRC / 'boot.ld'}",
                f"-Wl,-Map,{work / 'weave-first-stage.map'}", *objects]
        if clang:
            link += ["-fuse-ld=lld"]
        else:
            link += ["-lgcc"]
        subprocess.run([*link, "-o", str(elf)], check=True)
        binary = work / "weave-first-stage.bin"
        subprocess.run([objcopy, "-O", "binary", str(elf), str(binary)], check=True)
        if not 8 <= binary.stat().st_size <= 0x8000:
            raise ValueError("First-stage binary does not fit protected Flash")
        output.mkdir(parents=True, exist_ok=False)
        for item in (elf, binary, work / "weave-first-stage.map"):
            shutil.copyfile(item, output / item.name)
        print(f"Linked first-stage: {binary.stat().st_size} / 32768 bytes. No hardware modified.")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--root", required=True, help="Approved Ed25519 public key, hex")
    p.add_argument("--scope", required=True, help="Approved 32-byte OTP scope, hex")
    p.add_argument("--otp-offset", type=lambda s: int(s, 0), required=True)
    p.add_argument("--otp-size", type=lambda s: int(s, 0), required=True)
    p.add_argument("--compiler", default="arm-none-eabi-gcc")
    p.add_argument("--objcopy", default="arm-none-eabi-objcopy")
    a = p.parse_args()
    try:
        build(a.output, bytes.fromhex(a.root), bytes.fromhex(a.scope), a.otp_offset, a.otp_size, a.compiler, a.objcopy)
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        p.exit(1, f"First-stage build failed: {e}\n")


if __name__ == "__main__":
    main()
