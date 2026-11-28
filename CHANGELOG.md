# Changelog

## [1.0.4]

- USB API v3, Permissions API v2 and SDK ABI 89.6.
- BLE GATT v3 and NFC ISO-DEP v2 (experimental).
- Software keystore, encrypted storage recovery and capability discovery.
- Resource cleanup, network lifecycle, verified plugin loading and FAP memory optimizations.
- FreeRTOS 10.6.2, task diagnostics, MPU/SVC routing, FPU frames, DMA guards, an opt-in MPU task self-test, hardened FAP loading, update path validation, opt-in signed native FAP admission, DMA checks at task admission and an opt-in restricted FAP payload ABI with signed admission, WVI2 capability grants and bounded SVC-mediated SHA-256, HMAC-SHA256 and HKDF-SHA256, plus an opt-in deferred syscall mailbox with signed network-status access, bounded HTTP and TCP/UDP/WebSocket requests, paged responses and owner-scoped cancellation, plus a staged local-service mailbox for opt-in cryptography, vault/keystore, USB, BLE and NFC with signed group grants, bounded messages and lease cleanup, plus persistent per-app vault/keystore quotas accounting for journal files and explicit quota errors, plus an exclusive CDC ACM lease with WVI2 permission mediation, bounded stream I/O, legacy RPC/CLI separation and automatic restoration, plus owner-scoped cooperative cryptographic cancellation, deadline checkpoints, result zeroization and non-cancellable durable commit boundaries, plus an explicit signed restricted MPU build profile and a hardware-priority stack guard enforced by context switches and syscall buffer validation, with fail-closed build selection and separate RAM-updater configuration, plus restricted-task MemManage quarantine, safe replacement exception frames, owner-side fault cancellation and resource cleanup, plus lifetime-scoped CPU1 DMA arena leases, checked channel starts, full transfer-footprint validation and fail-closed detection of unknown DMA activity, plus an opt-in OTP-pinned CPU1 update authorization table binding the RAM stage, exact manifest and Flash pages, with offline Ed25519 records, authenticated preflight and per-page verification, plus an opt-in independently linked CPU1 reset verifier with WRP/RDP configuration checks, a relocated signed firmware layout, installed-page verification before execution, authenticated UART RAM-stage recovery, and durable authorization-table commit after Flash readback, plus independent ARM GCC build validation for standard, MPU and secure-boot profiles with ELF/vector checks and isolated CI logs, plus GCC signedness and attribute fixes, shell-safe OTP initializer handling and explicit source/object routing for the authenticated RAM updater, plus a unified root FBT CLI with isolated ARM validation profiles and preserved internal SDK modules, plus CPU2-aware Flash limits in the linker and ARM validation, and compact library diagnostics and size optimization.

## [1.0.3]

- Security API v4 and SDK ABI 89.3.
- Optimized SHA-256, HMAC, HKDF and PBKDF2.
- Cooperative cryptographic jobs with progress and cancellation.
- Hardware AES-GCM support and secure resource management.
- Cryptographic performance, RAM and stack benchmarks.
- uFBT-compatible SDK packaging and dedicated build command.
- Automated security, compatibility and firmware validation.
- Android firmware updates over USB/Bluetooth.
- Native Android APK update installation and complete Developer API reference.

## [1.0.2]

- Generic USB HID and CCID APIs.
- Extended cryptography and encrypted secret storage.
- Application permissions and IPv6 support.
- Firmware memory optimizations.

## [1.0.1]

- Networking API v3: HTTPS headers and file uploads.
- Request queue, transport notifications and socket events.
- Updated Android and desktop companions.
- Scoped socket sessions and safe FAP teardown.
- Reliable release checks and Android-assisted firmware updates.

## [1.0.0]

- Custom Flipper Zero firmware.
- Native FAP networking over USB/Bluetooth.
- Native file and app management.
- Android and desktop companions.
