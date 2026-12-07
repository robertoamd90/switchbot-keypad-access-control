# SKAC v0.1.0-beta.2

Firmware `0.1.0-beta.2+4m-dev-v2`. The firmware code is the same as [v0.1.0-beta.1](RELEASE_v0.1.0-beta.1.md); only the version string changes. That release lists the features, evidence and known limits, which all still apply.

## What changes

- **Web installer on GitHub Pages:** https://robertoamd90.github.io/switchbot-keypad-access-control/ ([ADR-043](DECISIONS.md#adr-043--the-web-installer-is-a-github-pages-site-built-from-each-release)).
  - It installs ESP32, ESP32-C3, ESP32-S3, ESP32-C6 and ESP32-C5.
  - S3, C6 and C5 are built and image-checked but not yet tested on hardware.
  - Installation erases saved settings, including Wi-Fi.
- **Ten release files:** a full image (`-full.bin`, written from `0x0`) and an application-only OTA image (`-ota.bin`) for each chip.
- **Bench boards on v0.1.0-beta.1:** they can move to this version with an application-only OTA, which keeps their configuration.
