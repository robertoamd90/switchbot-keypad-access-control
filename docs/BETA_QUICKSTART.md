# Quickstart

From a blank board to a working controller. Test with a SwitchBot Keypad Touch and an isolated load (a lamp or a relay with nothing important connected) before wiring a real door. Supported chips and their evidence: [Implementation status](IMPLEMENTATION_STATUS.md).

## Install or update

Read the [release notes](releases/) for the version you install. Disconnect access loads during installation, updates and recovery.

- **Fresh install on a spare device.** Open the [web installer](https://robertoamd90.github.io/switchbot-keypad-access-control/) in desktop Chrome or Edge and connect the board over USB. The installer detects the chip (ESP32, C3, S3, C6 or C5) and writes the full image of the latest release. This erases saved settings, including Wi-Fi. Alternatively, write the release's `skac-<chip>-…-full.bin` at `0x0` with esptool. ESP32-S3, C6 and C5 are not yet tested on hardware. To build the images yourself, see [Development](DEVELOPMENT.md).
- **Update an existing controller.** In **System → Firmware**, select the application image for the installed chip and layout. OTA writes the inactive slot, pauses outputs and reboots. Compatible OTA preserves saved settings and associations. Use `GET /api/system` to confirm target, layout, running ELF digest, slot and OTA status. The `VALID` state confirms bootloader acceptance. Rollback and invalid-image evidence are tracked with the current [implementation status](IMPLEMENTATION_STATUS.md). Initial-install flash parts can overwrite existing firmware and configuration. Use the application-only path for routine updates.
- **USB maintenance on a configured controller.** Verify the current application slot with `/api/system.running_offset` before an explicitly authorized application-only operation. The two slots for this layout are `0x40000` and `0x210000`. Preserve the existing partition table and NVS.

## Recover after installation or update

- **Browser installer does not connect.** Use desktop Chrome or Edge, a data-capable USB cable and the board's bootloader-entry sequence (hold BOOT while connecting) if it needs one. The page loads its flashing component from a CDN, so it needs internet access. As an alternative, write the release's `-full.bin` at `0x0` with esptool. Either way, a fresh install erases the board.
- **Network handoff fails.** Rejoin the controller's setup or recovery AP and check the Wi-Fi settings. Losing Wi-Fi does not open the AP by itself. An already configured recovery button opens it after a three-second hold while retaining pairing, settings and the existing authentication policy. The factory AP password applies only if it has not been changed.
- **OTA rejected or controller not back online.** Keep access loads isolated. If the interface is reachable, check the firmware error and verify the image target, layout and checksum before retrying. After reboot, verify `running_offset`, OTA state and ELF digest. The bootloader can return to the last valid slot if the new application fails health confirmation. Verify which image actually booted. If both LAN and recovery AP are unavailable, stop and identify the partition layout and active slot with authorized board service before any USB write. Keep full flash and erasure out of routine recovery.

## Network and clock

Set the **NTP server** under **System → Wi-Fi & AP → Clock synchronization**. The default is `pool.ntp.org`. Enter a hostname or a private LAN IPv4 address to use a local server. The controller synchronizes when it joins Wi-Fi and periodically while connected. A custom server is used exclusively. The setting is included in the redacted device settings backup and can be restored without reconnecting Wi-Fi.

For SwitchBot account association, allow the controller to reach these destinations.

| Destination | Transport |
| --- | --- |
| `account.api.switchbot.net` | TCP 443 |
| `wonderlabs.<region>.api.switchbot.net` (region returned by the account profile) | TCP 443 |
| Configured NTP server | UDP 123 |
| Configured DNS resolver | TCP/UDP 53 |

SwitchBot HTTPS authentication requires a valid clock for certificate verification. Normal BLE access decisions and GPIO actions work without Internet access or a synchronized wall clock. History uses its existing uptime fallback until wall-clock time is available.

## Set up local access

1. **Connect.** Join the isolated setup AP `SKAC-<MAC suffix>` with the lab default password `12345678` and open `http://192.168.4.1`. Select a Wi-Fi network from the scan results and follow the handoff. After provisioning, open the controller's LAN address. Local administration uses HTTP on a trusted network. Authentication is off by default. Enable it explicitly with a confirmed password if desired, and restrict LAN/AP access. [Administration boundaries](SECURITY.md#local-administration)
2. **Associate.** Use **Keypads → Add keypad**. Connect the SwitchBot account, choose a nearby account-matched Touch and follow the wizard. Association uses the account service and HTTPS verification with a valid clock. Configure a local NTP hostname or IPv4 address under **System → Wi-Fi & AP → Clock synchronization** if needed. After pairing, normal local BLE and GPIO operation are designed to work without internet, MQTT or a synchronized wall clock.
3. **Identify.** Open the individual keypad page. A recognized reference is highlighted for eight seconds. Give it a name and assign up to four saved actions. A new editor draft starts enabled. Authorization begins only after an enabled mapping is saved. Enhanced fingerprints can produce two native IDs. If both should grant the same access, assign each ID to the same actions. After physical credential changes or a keypad reset, **Suspend** the keypad, check every mapping, then **Resume** it. Manage PINs, NFC and fingerprints on the keypad in the SwitchBot app.
4. **Describe wiring.** Paste or edit the schema-4 JSON in **System → Hardware** and apply it. The template owns board exposure, reservations and optional LED/button roles. Use **Outputs → Add output** for each verified load, with its GPIO, polarity and enabled state. The generic SuperMini and Relay AC X2 templates contain no outputs. Verify electrical polarity and inactive startup behavior with an isolated load. [Hardware and template rules](HARDWARE.md)
5. **Configure actions.** Select a named output for ON/OFF/TOGGLE/PULSE, or set a topic and payload for optional MQTT. Set pulse duration per action. Save the action before using **Test → Run now**, which executes the saved ID at the current revision. History distinguishes manual tests from keypad events. The live output view displays commanded state. It has no relay-contact sensing. MQTT queue admission and submission to the client are separate outcomes, without broker delivery confirmation.

## Maintain the controller

- **History and diagnostics.** Each keypad page filters its own history. Global history can page, export, clear or adjust retention within available resources. History uses uptime when wall time is unavailable. Sudden power loss can discard records awaiting the periodic flush. The diagnostics console is a separate fixed-message RAM log.
- **Backup and restore.** Use the compact `.skac` file for access settings. Validate compatibility before applying it with the current revision. The device settings JSON is a reviewed reference for the individual Wi-Fi/AP/MQTT/admin forms. Enter excluded passwords again where required. Touch metadata carries no pairing keys. These exports do not clone a controller. [Backup and restore contracts](API_CONTRACTS.md#configuration-history-and-recovery)
- **Suspend a keypad.** On its device page, **Suspend keypad** stops every action for that keypad (including When denied and Always) while credentials are still recognized and recorded in History; single-use credentials are not consumed. Credentials, schedules and assignments are unchanged. Before resuming after credential changes on the keypad itself, check every mapping. **Resume keypad** restores the configured behavior.
- **Remove a keypad.** On its device page, confirm **Remove keypad**. This revokes local mappings, drops the local association and clears its local history. Shared actions and other device mappings remain. Active outputs stop during removal. A partial failure can leave revocation applied and require retry. The physical keypad credentials and SwitchBot account membership are managed separately.

## Updating across incompatible versions

Before the first stable release, a new version can refuse the saved access configuration and `.skac` backups of an older one. The release notes say when. Wi-Fi, MQTT, web login and keypad pairings are kept. The board template, outputs, actions, profiles and credentials must be restored from a readable copy, and an AI agent can translate that copy when its format changed too:

1. **Before updating**, use **System → Backup → Export readable JSON**. It leaves out the URL, headers and body of HTTP actions, so copy those from the action editor.
2. **Update** in **System → Firmware**. Until the configuration is restored, every credential is refused and outputs stay inactive, so keep another way in.
3. Use **Reset access settings**, then **Restore from file…** with the JSON.
4. **If the file is refused**, give it to your agent with the release notes and the [API contracts](API_CONTRACTS.md), and ask for a file in the new format. Review the result, then restore it: the firmware validates it like any other backup. The ESP32-C3 accepts JSON files under 7,936 bytes; for a larger one the agent can recreate the entries through the API.
5. **Enter secrets yourself** on the web page instead of giving them to the agent, then enable the HTTP actions again.
6. **Check and re-enable.** Restoring onto a reset controller turns off credentials and Default access whose profile drives an output. Compare each with the old configuration, enable it, and test every action with the load isolated.

The JSON contains names, keypad addresses and MQTT messages. Share it only with an agent you trust.
