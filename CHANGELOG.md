# Changelog

## [1.0.8]

- Light mode synced between Flipper, Android and desktop.
- Flipper setting to toggle Light mode.
- Desktop hides the last frame in Light mode.

## [1.0.7]

- Loader runs portable FAPs built for other API versions.
- Gauge icon for Light mode on Android.

## [1.0.6]

- Remote text input from Android and desktop with encrypted reply.
- Weave API v4 and SDK ABI 89.7.
- Light mode over USB and Bluetooth to free Flipper RAM.
- Desktop sends copied text to the Flipper input.

## [1.0.5]

- Safer SD animation loading.
- Safer vault deletion and wider permission mask.
- Restricted upload paths and less idle SD polling.
- Fewer built-in animations to fit flash.
- Secure-boot CI profile is compile-only.

## [1.0.4]

- USB API v3, Permissions API v2 and SDK ABI 89.6.
- BLE GATT v3 and NFC ISO-DEP v2 (experimental).
- Software keystore, encrypted storage recovery and capability discovery.
- Resource cleanup, network lifecycle, verified plugin loading and FAP memory optimizations.
- FreeRTOS 10.6.2, MPU/SVC routing and DMA guards.
- Hardened FAP loading with opt-in signed admission.
- Restricted FAP syscalls for crypto, network, vault, USB, BLE and NFC.
- Opt-in secure-boot update verification.
- Unified FBT CLI and ARM validation.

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
