<div align="center">

# SwitchBot Keypad Access Control

### Your keypad. Your rules.

Turn a **SwitchBot Keypad Touch** and an **ESP32** into a standalone access controller.<br>
Fingerprint, PIN or NFC in. Relay, MQTT or HTTP out. No hub, no cloud, no lock required.

[![Install in your browser](https://img.shields.io/badge/Install_in_your_browser-ESP32_·_C3_·_S3_·_C6_·_C5-2ea44f?style=for-the-badge&logo=googlechrome&logoColor=white)](https://robertoamd90.github.io/switchbot-keypad-access-control/)

[![Latest release](https://img.shields.io/github/v/release/robertoamd90/switchbot-keypad-access-control?include_prereleases&label=release)](https://github.com/robertoamd90/switchbot-keypad-access-control/releases)
[![License: GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue)](LICENSE)
[![ESP-IDF v6.0.3](https://img.shields.io/badge/ESP--IDF-v6.0.3-e7352c)](https://github.com/espressif/esp-idf)

</div>

---

The SwitchBot Keypad Touch is a well-built outdoor keypad with a fingerprint reader, PIN pad and NFC reader, but on its own it only talks to a SwitchBot Lock. **SKAC** lets an ESP32 pair with the keypad over Bluetooth and make the access decision itself: who is at the door, whether they are allowed right now, and what should happen next.

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "fontSize": "16px", "edgeLabelBackground": "#ffffff", "lineColor": "#6e7781", "primaryTextColor": "#1f2328"}, "flowchart": {"curve": "basis", "wrappingWidth": 400, "nodeSpacing": 30, "rankSpacing": 70, "padding": 18}, "markdownAutoWrap": false}}%%
flowchart LR
    KP["🔢<br/><b>SwitchBot Keypad Touch</b><br/>fingerprint · PIN · NFC"]
    SK["📡<br/><b>SKAC</b> · ESP32<br/>local access decisions"]
    GP["🔌<br/><b>GPIO</b><br/>relays"]
    MQ["📨<br/><b>MQTT</b><br/>publish"]
    HT["🌐<br/><b>HTTP</b><br/>requests"]

    KP == "Bluetooth LE" ==> SK
    SK ==> GP
    SK ==> MQ
    SK ==> HT

    classDef keypad fill:#24292f,stroke:#24292f,color:#ffffff
    classDef core fill:#1f6feb,stroke:#1f6feb,color:#ffffff
    classDef out fill:#dafbe1,stroke:#4ac26b,color:#116329
    class KP keypad
    class SK core
    class GP,MQ,HT out
```

Once set up, every decision is made on the controller, which is designed to keep granting access without internet, without the router and without any app open.

## Features

**Keypads and credentials**
- Guided pairing: sign in to your SwitchBot account once, pick your keypad by name from the nearby ones, done.
- Recognises fingerprints, PINs, NFC cards and the keypad's Lock button. Present a credential and it lights up on the keypad page, ready to name.
- Up to four keypads per controller, each with its own credentials (tested so far with one). Suspend or remove a keypad from its page.

**Access profiles**
- A **profile** groups up to four actions: one fingerprint can open the gate *and* send a notification. Give each credential one profile, and change it in one place for everyone who uses it.
- **Default access** per keypad: credentials without their own settings use a chosen profile, so a PIN or fingerprint added in the SwitchBot app works right away. A credential you name can keep following it. Off unless you turn it on.
- **Schedules**: weekly time windows per profile, in your time zone with automatic daylight saving.
- **Single-use credentials** for guests and deliveries: the code works once, then disables itself.
- **Conditions**: run an action when access is granted, when it is denied, or always. Get notified when a known credential is refused, for example outside its schedule.

**Actions**
- **Relays and GPIO**: on, off, toggle or pulse (1 ms to 60 s), with configurable polarity, on any pin your board exposes.
- **MQTT**: publish to your broker and drive Home Assistant, Node-RED or any MQTT automation.
- **HTTP requests**: GET, POST, PUT, PATCH or DELETE with custom headers and Bearer tokens. Push a phone notification through ntfy or call any webhook.
- Variables such as `${credential}`, `${keypad}`, `${method}`, `${profile}`, `${decision}` and `${timestamp}` fill in the message for you.
- **Test** any saved action from the web page before trusting it.

**Built-in web interface**
- Setup access point with Wi-Fi scan, light and dark theme, optional password.
- **Access history** per keypad and global, with export.
- **Live diagnostics** console in the browser.
- **Backup and restore** of your configuration.
- **Firmware updates** from the browser, with automatic rollback if the new version fails to start.

## How it works

**Pairing and every credential.** The SwitchBot account is used once, to pair each keypad. After that, the keypad and the controller talk directly over Bluetooth with their own shared key.

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "actorBkg": "#ddf4ff", "actorBorder": "#54aeff", "actorTextColor": "#0a3069", "actorLineColor": "#8c959f", "signalColor": "#57606a", "signalTextColor": "#24292f", "noteBkgColor": "#fff8c5", "noteBorderColor": "#d4a72c", "noteTextColor": "#24292f", "labelBoxBkgColor": "#f6f8fa", "labelBoxBorderColor": "#8c959f", "labelTextColor": "#24292f", "loopTextColor": "#24292f", "sequenceNumberColor": "#ffffff"}, "sequence": {"mirrorActors": false}}}%%
sequenceDiagram
    autonumber
    actor U as 🧑 Installer
    participant S as 📡 SKAC · ESP32
    participant C as ☁️ SwitchBot cloud
    participant K as 🔢 Keypad Touch

    rect rgba(84, 174, 255, 0.10)
        Note over U,K: PAIRING — once per keypad
        U->>S: sign in to the SwitchBot account, pick the keypad
        S->>C: login over HTTPS, certificate verified
        C-->>S: the keypad's communication key
        S->>K: provisioning over Bluetooth, encrypted with that key
        Note over S,K: installs a fresh random shared key<br/>and the controller's Bluetooth address
        Note over S: account password and token are not stored
    end

    rect rgba(74, 194, 107, 0.10)
        Note over U,K: EVERY CREDENTIAL — local, no cloud
        K->>S: connect and open a session
        S-->>K: fresh 12-byte nonce
        K->>S: credential event, AES-128-GCM with the shared key
        S->>S: check the tag, drop the event on mismatch
        S-->>K: encrypted reply
        S->>S: access decision and actions
    end
```

**What happens when someone presents a credential.** Every check runs on the controller, in this order. Each outcome is recorded in the access history.

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Helvetica, Arial, sans-serif", "fontSize": "14px", "edgeLabelBackground": "#ffffff", "lineColor": "#6e7781", "primaryTextColor": "#1f2328"}, "flowchart": {"curve": "basis", "wrappingWidth": 400, "nodeSpacing": 22, "rankSpacing": 32}, "markdownAutoWrap": false}}%%
flowchart TD
    E(["🔢 Credential presented on the keypad"]) --> V("Authentic, from a paired keypad, not a replay?")
    V -- no --> X1["⛔ dropped · nothing runs"]
    V -- yes --> C("Known credential?")
    C -- no --> X3["⛔ unknown credential · nothing runs"]
    C -- yes --> S("Keypad suspended?")
    S -- yes --> X4["⏸️ suspended · nothing runs"]
    S -- no --> EN("Credential enabled?")
    EN -- no --> KO
    EN -- yes --> SC("Schedule allows it now?")
    SC -- "outside the window<br/>or clock not synced" --> KO
    SC -- "yes, or no schedule" --> R("Actions assigned?")
    R -- no --> X5["⚪ no rule · nothing runs"]
    R -- yes --> SU("Single use?")
    SU -- "yes: marked as used in flash first<br/>(denied if the write fails)" --> OK
    SU -- no --> OK["✅ GRANTED<br/>actions set to Granted or Always"]
    KO["🟠 DENIED<br/>actions set to Denied or Always"]
    OK & KO & X3 & X4 & X5 --> H[("📜 Access history")]

    classDef q fill:#ddf4ff,stroke:#54aeff,color:#0a3069
    classDef stop fill:#ffebe9,stroke:#ff8182,color:#82071e
    classDef deny fill:#fff1e5,stroke:#fb8f44,color:#762c00
    classDef ok fill:#dafbe1,stroke:#4ac26b,color:#116329
    classDef neutral fill:#f6f8fa,stroke:#afb8c1,color:#24292f
    class V,C,S,EN,SC,R,SU q
    class X1,X3,X4 stop
    class KO deny
    class OK ok
    class E,X5,H neutral
```

## Get started

1. **Flash.** Open the **[web installer](https://robertoamd90.github.io/switchbot-keypad-access-control/)** in Chrome or Edge on a computer, plug in the ESP32 over USB and press **Connect device & install**. The chip is detected automatically.
2. **Connect.** Join the Wi-Fi network `SKAC-xxxx` (password `12345678`), open `http://192.168.4.1` and choose your home Wi-Fi.
3. **Pair and configure.** In **Keypads → Add keypad**, pair the Touch. Add your relay in **Outputs**, create what it should do in **Actions**, then assign actions to credentials on the keypad page.

The **[quickstart](docs/BETA_QUICKSTART.md)** walks through every step, including network requirements and recovery.

**Updating** a configured controller: download the chip's `-ota.bin` from the [latest release](https://github.com/robertoamd90/switchbot-keypad-access-control/releases) and upload it in **System → Firmware**. Settings and pairings are kept.

## Hardware

| Chip | Status |
| --- | --- |
| ESP32 | ✅ Tested (Relay AC X2 board) |
| ESP32-C3 | ✅ Tested (SuperMini) |
| ESP32-S3 · ESP32-C6 · ESP32-C5 | 🧪 Built and checked, waiting for hardware testers: [tell us how it goes](https://github.com/robertoamd90/switchbot-keypad-access-control/issues) |

Any board with one of these chips and at least 4 MB of flash. There are no per-board builds: you describe your board's pins in the web interface (**System → Hardware**) and add outputs where your relays are. [Hardware guide](docs/HARDWARE.md)

You also need a **SwitchBot Keypad Touch** and, for pairing only, a SwitchBot account.

## Good to know

- **Beta software.** Tested on two bench boards. Try it on a gate or a lamp before trusting it with your front door.
- **Updates between beta versions may reset the access configuration.** The firmware does not convert formats, so a new version can refuse older backups; the release notes say when. Compatibility will be guaranteed from the first stable release. Until then you can have your own AI agent carry the configuration over: see [updating across incompatible versions](docs/BETA_QUICKSTART.md#updating-across-incompatible-versions).
- **Fingerprints, PINs and cards are enrolled in the SwitchBot app.** SKAC decides what each of them does.
- **The keypad's radio protocol has known limits.** SKAC uses the manufacturer's protocol as it is, the same one the SwitchBot lock uses. It rejects replayed, altered and invented messages, but it is not proof against an advanced attacker on site with dedicated radio equipment. Keep another way in and mount the controller out of reach.
- **Keep it on your local network.** The web interface uses plain HTTP; never expose it to the internet. See [security](docs/SECURITY.md), and report vulnerabilities privately as described there.

## Documentation

| | |
| --- | --- |
| [Quickstart](docs/BETA_QUICKSTART.md) | Installation, setup, maintenance and recovery |
| [Hardware](docs/HARDWARE.md) | Chips, board templates, GPIO rules |
| [Security](docs/SECURITY.md) | Trust boundaries and vulnerability reporting |
| [Release notes](docs/releases/) | What changed in each version |
| [Documentation map](docs/README.md) | Everything else: architecture, API, development, decisions |

Contributors and AI agents: start from [AGENTS.md](AGENTS.md).

## License and contributions

SKAC-authored material is GPL-3.0-only; see [LICENSE](LICENSE) and [licensing policy](LICENSE_POLICY.md). This does not license third-party material with unresolved rights. Wi-Fi/AP/authentication, HTTP helpers/UI styling and the diagnostic ring adapt GPL-licensed BBB source with [notices](THIRD_PARTY_NOTICES.md); no unlicensed bridge source or fixtures are imported. Contributions must document ownership and compatible licensing. This is an **independent implementation with documented provenance**, not a formally separated clean-room process.

### Project Origins & Acknowledgements

SwitchBot Keypad Access Control (SKAC) is an independent open-source project inspired by the work of [Pierluigi Zagaria](https://github.com/pierluigizagaria) and his [SwitchBot Keypad Bridge](https://github.com/pierluigizagaria/switchbot-keypad-bridge), which demonstrated the feasibility of using SwitchBot keypads independently of a physical SwitchBot Lock.

SKAC is designed as a separate project, not as a fork or port of SwitchBot Keypad Bridge. Its goal is to deliver a standalone access control platform through an independently developed protocol implementation and a native ESP-IDF architecture.

Its firmware infrastructure is intended to build upon selected components of [BluButtonBridge](https://github.com/robertoamd90/blu-button-bridge), respecting its GPL-3.0 license.

We gratefully acknowledge Pierluigi and the contributors to the original project for their research and inspiration.

SKAC is an independent community project and is not affiliated with or endorsed by SwitchBot.
