# Hardware security integration — 1.0.4 source candidate

The policy code in `applications/services/weave/weave_hardware_policy.{h,c}` is internal and not an SDK contract. Neither `WEAVE_CAP_HARDWARE_ANTI_ROLLBACK` nor `WEAVE_CAP_MEMORY_ISOLATION` may be set. The native FAP loader still runs privileged tasks.

## Protected anchor

A production backend must implement protected, durable, atomic compare-and-advance of a generation and SHA-256 digest, scoped to a provisioned object. A monotonic integer alone does not prevent replacement by a different valid record at the same generation. The backend must reject unauthorized changes and prevent reset, replay and cloning. No ordinary SD/flash file or volatile test double qualifies.

The trusted coordinator must authenticate a candidate including its scope, generation and digest, write and verify the exact candidate durably, then commit the protected anchor. Recovery must read the anchor again if acknowledgement is lost. The previously committed bytes must remain recoverable until the anchor advances. If the anchor points to missing or altered data, fail closed; do not roll back automatically. Provisioning, deletion/tombstones and migration must themselves be protected. A production firmware anti-rollback scheme also needs an authenticated immutable boot path that checks the anchor before execution, including DFU/recovery/update paths. The present DFU path can enter system ROM; no such enforced chain has been demonstrated. Do not program OTP, change option bytes, disable recovery or lock debug access based on this source candidate.

The internal `weave_trusted_record` coordinator implements this ordering over two durable slots per scope (slot index = generation modulo two). It verifies the active slot before staging, hashes and authenticates the candidate, reads back the staged record before advancing the anchor, and wipes temporary buffers. Recovery selects only the slot matching the protected anchor; it does not select the highest generation on disk. A lost acknowledgement can be retried idempotently. The caller must serialize each scope and provide trusted SHA-256, an authenticated/protected anchor backend and durable slot I/O. The coordinator is not wired into the ordinary vault or firmware update paths. It does not provision an anchor, and it cannot prevent concurrent writes by another privileged actor or guarantee physical durability of a dishonest backend.

## MPU integration

The existing HAL MPU code protects null access and stack guards, but does not isolate native FAPs. `configENABLE_MPU` is intentionally unchanged and `freertos.scons` still selects the non-MPU ARM_CM4F port. Enabling the bit alone is unsafe. The tested layout policy validates four disjoint exact MPU regions in an exclusively reserved RAM arena: code RX, read-only data R/XN, mutable data RW/XN, and stack RW/XN. The internal encoder additionally prepares ARMv7-M RBAR/RASR values for four regions (RX, R/XN, RW/XN, RW/XN) and rejects collisions with reserved region indices or an insufficient region budget. It does not program the MPU. This is only a layout/descriptor check. The port must program and switch these regions, allocate suitably aligned exclusive memory, ensure privileged kernel memory is not mapped, and enforce unprivileged execution. It must also account for the STM32WB region budget and privileged static regions, validate the ELF loader and relocation rules, provide a constrained syscall ABI with checked copy-in/copy-out and validated handles, mediate all DMA and peripheral access, keep callbacks out of privileged context, and terminate tasks safely on faults. Legacy privileged FAPs can still bypass software boundaries and must not coexist with a claimed hostile-code isolation guarantee unless they are explicitly trusted. Compatibility with existing exported native APIs cannot be assumed.

## Validation

Run `python firmware/site_scons/tools/tests/test_hardware_policy.py` from the repository root. The tests exercise actual policy and HAL source using synthetic backends/register interfaces with ASan and UBSan. They are not electrical or on-target tests. Compile the full firmware using the original dependency bootstrap and toolchain on a connected host. The archive omits upstream dependency sources; `weave_deps.py` fetches them from the configured upstream ref and checks Monocypher's release hash. A real device and an approved threat model and provisioning/recovery design are required to verify the protected anchor and MPU integration. The release gate remains closed until evidence for every required check is recorded.

## Imported hardware sources — native primitives

The supplied dependency export was validated against all 5,080 SHA-256 entries.
It contains FreeRTOS V10.5.1, with the ARM_CM4_MPU port and legacy MPU wrappers.
That port must not be enabled as a hostile-native-code boundary: CVE-2024-28115
applies through V10.6.1. Upgrade to an audited patched kernel with MPU wrappers
v2 and access-control lists; then port Furi's task creation, context switch,
linker layout and API mediation. Merely changing the port selection is unsafe.

`weave_hardware_stm32.c` now provides actual STM32WB MPU register installation and
removal for four reserved regions. Installation requires a privileged handler
with PRIMASK set, an enabled MPU with privileged background access, a trusted
exclusive SRAM1 arena, and unused region indices 3 or higher. It rejects any
existing region granting unprivileged access (including the existing Furi stack
guard until the scheduler explicitly reconfigures it). It verifies register
readback and clears its own slots on failure. The scheduler does not call this
function yet; it does not switch CONTROL.nPRIV, arbitrate DMA, or provide a
syscall gateway. It must not be used to claim FAP isolation.

`weave_otp_anchor.c` implements a signed, append-only record reader with strict
scope, generation and digest binding, using the actual Monocypher Ed25519
implementation. The STM32 backend reads the real 1 KiB OTP area with explicit
bounds and alignment checks. No address is reserved by default. A provisioned
window and a separately authenticated root public key are mandatory. Every
144-byte record must be intact, signed and contiguous; a torn or corrupt slot
fails closed. Seven records fit even if the entire 1 KiB were available, so this
format is not suitable for high-frequency counters or general vault updates.
Factory OTP is already used by Flipper. There is no OTP programming function,
no immutable boot root, no protected key enrollment, and no integrated anchor
advance/recovery path. Neither hardware capability bit is enabled.

New hardware source translation units were cross-compiled with Clang targeting
ARM Cortex-M4 hard-float against the supplied STM32WB CMSIS headers, not linked
into a full firmware image. The OTP host test uses the real Monocypher library
under ASan/UBSan. No OTP bytes, option bytes or device recovery settings were
changed. Physical testing and the original ARM GCC toolchain remain required.

## Transactional OTP append and update-stage authentication

`weave_otp_anchor_advance` validates the signed next generation against the
expected committed generation and digest before programming anything. It
programs only erased doublewords, writes the magic last, verifies each write
and verifies the complete journal. A retry of an already committed record does
not consume another slot. A torn record intentionally blocks the journal;
there is no fallback to an older anchor. Tests inject failure before and after
each programmed word. The private native HAL writer uses the existing CPU2
flash coordination and readback; it is compiled only if
`WEAVE_OTP_PROVISIONING_ENABLED` is explicitly defined. It is not an SDK API
or a boot-time action. Flash error/crash handling remains the existing HAL's.

A separate opt-in `WEAVE_BOOT_OTP_AUTHENTICATION` causes the update-stage
loader to check SHA-256 against the signed committed OTP anchor on the exact
RAM image before copying/jumping. Neither flag is enabled by default. Both
require explicit build-time `WEAVE_BOOT_OTP_OFFSET`, `WEAVE_BOOT_OTP_SIZE`,
`WEAVE_BOOT_OTP_ROOT_KEY` (32-byte initializer), and `WEAVE_BOOT_OTP_SCOPE`
(32-byte initializer). The 128-byte lower bound is only a conservative floor,
not approval to use any particular factory OTP window. The caller must inspect
and reserve a safe window, arrange trusted key enrollment, exclusive writer
serialization and durable candidate storage. The optional boot gate refuses
execution with less than 8 KiB of reserved boot stack; actual peak usage and
full linkage remain to be tested. No provisioned configuration is shipped.
The gate covers the RAM updater only, not the final DFU payload, ROM DFU,
debug/recovery or the initial reset path. An embedded public key in ordinary
replaceable firmware does not create an immutable root of trust. Neither
anti-rollback nor secure boot is claimed on the stock hardware configuration.

For MPU, the thread stack guard now permits reads only in privileged mode;
it no longer creates an unprivileged readable exception to the intended
region policy. `weave_mpu_dispatch_call` implements a narrow internal SHA-256
message gateway with validated address ranges, copy-once request, bounded
input and output, and wiped kernel buffers. It is tested using synthetic user
memory and real SHA-256. It is NOT connected to SVC, FreeRTOS context switching,
or external FAP loading. Trusted copy callbacks and task/DMA exclusion are
required. The provided FreeRTOS 10.5.1 remains on ARM_CM4F (non-MPU); the
patched source could not be retrieved in this environment. Migration to an
audited kernel with MPU wrapper v2 and ACL, full firmware linkage, DMA and
fault handling, and target tests are mandatory before the isolation bit may
be advertised. Both hardware capability bits remain off.


## FreeRTOS migration to V10.6.2

The official V10.6.2 archive is pinned to SHA-256
`a3b1de0048ea57c0864fcf67552d6246ecc388a35332451ab8d865f768dea82f`.
The dependency manager uses a version-specific cache and refuses the old
upstream submodule. The full official source release replaces V10.5.1.
The TCB mirror uses the current TLS layout, with a compile-time size check;
the thread scrubber clears TLS before deleting its task handle.

All eight normal kernel/port translation units and the nine MPU v2
kernel/port/wrapper translation units were compiled with Clang targeting
Cortex-M4 hard-float, using the real kernel, Furi and STM32 headers plus
minimal freestanding libc declarations. TCB size and offsets were checked
against the actual private kernel TCB in both configurations. The MPU test
configuration enabled wrapper v2, ACL and kernel-only system calls, and
disallowed unprivileged critical sections. This is compile-only, not a linked
or executed firmware. All thirteen host regression scripts passed.

The default build still uses ARM_CM4F with MPU task isolation disabled.
Furi currently treats raw TCB addresses as FuriThreadId, assumes static task
creation returns the container address, and accesses private TCB members.
The v2 wrappers use opaque object handles, so the default port cannot safely
be switched without a Furi handle/ISR migration, compatible linker sections,
region allocation, SVC mediation, and a restricted FAP API. No hardware
capability is newly advertised. Secure boot still requires an immutable
root of trust and device-specific provisioned OTP settings; no OTP or option
bytes are written by this release.
