# SwitchBot Keypad Access Control (SKAC)

**Your keypad. Your rules.**

Open-source standalone access control firmware for SwitchBot Keypad, powered by ESP32. Local credentials, GPIO relays, MQTT and web configuration.

> **Beta.** SKAC is under active development and has been tested on two bench boards. Do not use it on a production access system yet. There is no settings compatibility between beta versions: an update may require reconfiguring the controller.

## What it does

- Pairs with a **SwitchBot Keypad Touch** through a guided setup and identifies fingerprints, PINs, NFC cards and the Lock button locally.
- Decides access on the controller: each credential triggers up to four actions, with optional schedules, single use and conditions on allowed or denied attempts.
- Drives **GPIO relays** (on, off, toggle, pulse), publishes **MQTT** messages and sends **HTTP requests**.
- Is designed to keep deciding access and driving relays without internet, Wi-Fi router, MQTT broker or open web page once set up.
- Has an embedded web interface for setup, access history, live diagnostics, backups and firmware updates.

Physical credentials are enrolled and removed in the SwitchBot app. SKAC manages what each credential does.

## Supported chips

| Chip | Status |
| --- | --- |
| ESP32, ESP32-C3 | Tested on hardware |
| ESP32-S3, ESP32-C6, ESP32-C5 | Built and image-checked, not yet tested on hardware: feedback welcome |

All builds need at least 4 MB of flash. Board wiring is configured at runtime, so one image per chip serves every board. [Hardware and limits](docs/HARDWARE.md)

## Install

- **New board:** open the **[web installer](https://robertoamd90.github.io/switchbot-keypad-access-control/)** in desktop Chrome or Edge and connect the board over USB. It detects the chip and writes the complete firmware, **erasing any saved settings, including Wi-Fi**.
- **Update a configured controller:** download the chip's `-ota.bin` from the [releases](https://github.com/robertoamd90/switchbot-keypad-access-control/releases) and upload it in **System → Firmware**. Settings and keypad associations are kept.
- **Manual flashing:** each release also has a `-full.bin` per chip, to write at `0x0` with esptool.

Then follow the [quickstart](docs/BETA_QUICKSTART.md): Wi-Fi setup, keypad association, outputs and actions.

## Security

The web interface uses plain HTTP and is meant for a trusted local network or the setup access point. Local authentication is optional and off by default. Never expose the controller to the internet. See [security boundaries](docs/SECURITY.md) and report vulnerabilities privately as described there.

## Documentation

Start from the [documentation map](docs/README.md). Contributors and AI agents: read [AGENTS.md](AGENTS.md) first.

## License and contributions

SKAC-authored material is GPL-3.0-only; see [LICENSE](LICENSE) and [licensing policy](LICENSE_POLICY.md). This does not license third-party material with unresolved rights. Wi-Fi/AP/authentication, HTTP helpers/UI styling and the diagnostic ring adapt GPL-licensed BBB source with [notices](THIRD_PARTY_NOTICES.md); no unlicensed bridge source or fixtures are imported. Contributions must document ownership and compatible licensing. This is an **independent implementation with documented provenance**, not a formally separated clean-room process.

### Project Origins & Acknowledgements

SwitchBot Keypad Access Control (SKAC) is an independent open-source project inspired by the work of [Pierluigi Zagaria](https://github.com/pierluigizagaria) and his [SwitchBot Keypad Bridge](https://github.com/pierluigizagaria/switchbot-keypad-bridge), which demonstrated the feasibility of using SwitchBot keypads independently of a physical SwitchBot Lock.

SKAC is designed as a separate project, not as a fork or port of SwitchBot Keypad Bridge. Its goal is to deliver a standalone access control platform through an independently developed protocol implementation and a native ESP-IDF architecture.

Its firmware infrastructure is intended to build upon selected components of [BluButtonBridge](https://github.com/robertoamd90/blu-button-bridge), respecting its GPL-3.0 license.

We gratefully acknowledge Pierluigi and the contributors to the original project for their research and inspiration.

SKAC is an independent community project and is not affiliated with or endorsed by SwitchBot.
