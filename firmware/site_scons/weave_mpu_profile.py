"""Fail-closed build selection for the restricted CPU-MPU FAP profile."""
import re

PROFILE_FLAGS = ("WEAVE_MPU_PRODUCTION", "WEAVE_EXPERIMENTAL_MPU_TASKS",
                 "WEAVE_NATIVE_FAP_AUTH", "WEAVE_RESTRICTED_FAP")
ROOT_FLAG = "WEAVE_NATIVE_FAP_ROOT_HEX"


def profile_define(item):
    return isinstance(item, str) and item.partition("=")[0] in (*PROFILE_FLAGS, ROOT_FLAG)


def production_defines(extra_defines, is_base_firmware):
    values = {}
    for item in extra_defines:
        name, sep, value = item.partition("=")
        values.setdefault(name, []).append(value if sep else None)
    for flag in PROFILE_FLAGS:
        if flag in values and values[flag] not in ([None], ["1"]):
            raise ValueError(f"{flag} must be a single enabled selector")
    production = PROFILE_FLAGS[0] in values
    if production or "WEAVE_NATIVE_FAP_AUTH" in values or "WEAVE_RESTRICTED_FAP" in values:
        roots = values.get(ROOT_FLAG, [])
        if (len(roots) != 1 or not roots[0] or
                not re.fullmatch(r"[0-9a-fA-F]{64}", roots[0]) or int(roots[0], 16) == 0):
            raise ValueError("Restricted or authenticated FAP mode requires one explicit nonzero 32-byte Ed25519 public key")
    if not production and "WEAVE_RESTRICTED_FAP" in values:
        if not all(flag in values for flag in PROFILE_FLAGS[1:3]):
            raise ValueError("WEAVE_RESTRICTED_FAP requires the MPU port and FAP authentication")
    if not production or not is_base_firmware:
        return []
    return [flag for flag in PROFILE_FLAGS[1:] if flag not in values]


def firmware_defines(inherited, extra_defines, is_base_firmware):
    """Remove inherited profile options, then apply them only to base firmware.

    The initial SCons C/C++ environment already contains --extra-define values.
    Filtering only the newly added flags would leave explicit ones in the RAM updater.
    Keep unrelated inherited flags in their original order.
    """
    implied = production_defines(extra_defines, is_base_firmware)
    effective = [item for item in inherited if not profile_define(item)]
    if is_base_firmware:
        effective.extend(item for item in extra_defines if profile_define(item))
        effective.extend(implied)
    return effective


# A bare -DNAME={a,b,...} may be expanded by the shell used by SCons.
# Encode the two binary initializers as eight shell-safe numeric words each.
# The public CLI format is unchanged; C reconstructs the exact byte order.
OTP_INITIALIZERS = ("WEAVE_BOOT_OTP_ROOT_KEY", "WEAVE_BOOT_OTP_SCOPE")


def shell_safe_defines(extra_defines):
    result = []
    seen = set()
    for item in extra_defines:
        name, sep, value = item.partition("=")
        if any(name.startswith(prefix + "_WORD") for prefix in OTP_INITIALIZERS):
            raise ValueError("Internal OTP word definitions are not CLI options")
        if name not in OTP_INITIALIZERS:
            result.append(item)
            continue
        if name in seen:
            raise ValueError(f"Duplicate {name} definition")
        seen.add(name)
        if not sep or not re.fullmatch(r"\s*\{[^{}]*\}\s*", value):
            raise ValueError(f"{name} requires a 32-byte C initializer")
        fields = value.strip()[1:-1].split(",")
        if len(fields) == 33 and not fields[-1].strip():
            fields.pop()
        if len(fields) != 32:
            raise ValueError(f"{name} requires exactly 32 bytes")
        raw = bytearray()
        for field in fields:
            token = field.strip()
            if not re.fullmatch(r"(?:0[xX][0-9a-fA-F]+|[0-9]+)[uU]?", token):
                raise ValueError(f"Invalid byte in {name}")
            token = token.rstrip("uU")
            base = 16 if token.lower().startswith("0x") else (8 if token.startswith("0") and len(token) > 1 else 10)
            byte = int(token, base)
            if not 0 <= byte <= 255:
                raise ValueError(f"Invalid byte in {name}")
            raw.append(byte)
        for i in range(8):
            result.append(f"{name}_WORD{i}=0x{raw[i*4:i*4+4].hex()}U")
    return result
