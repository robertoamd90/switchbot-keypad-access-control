# Keypad configuration UX

Accepted maintainer requirements. This governs the implemented prototype flow; current validation and remaining physical acceptance are recorded in IMPLEMENTATION_STATUS.md. Persistent credential names, profiles and per-keypad Default access are integrated (ADR-045).

## Keypads overview

Each registered keypad is one self-contained row in a compact list: friendly name, model/MAC, its own connection/readiness state, battery (reading age as a tooltip), last detected event, Refresh battery and Open. Add keypad opens a dedicated association page. Do not show a singleton keypad status or battery-refresh control outside a device card. Controller Wi-Fi/AP status may remain global.

## Individual keypad page

Show a back link, the selected keypad name/MAC/status, and its credentials/events only. Persisted known credentials remain listed across reloads. The latest 32 observed supported references appear as unconfigured entries, evicting oldest unsaved observations; observing one never grants access. Discovery here means presenting a credential to the keypad, not assuming BLE can enumerate every stored fingerprint/PIN/NFC entry.

Above the credential list, a Default access card selects one profile (Off by default) and the credential types it covers (PIN, Fingerprint, NFC; all checked when first turned on). Its hint explains that Off means credentials without settings of their own run no action, and, when on, that anyone able to add a credential to the keypad in the SwitchBot app, including shared account users, gets this access. The Lock button is never covered.

A credential row shows method, native reference, user-assigned name, its profile with the profile's actions and schedule, and last detection. An unsaved detected credential covered by Default access shows the default profile and a Default access state. Include Lock as a separate event. Use a stable device/generation/method/reference key; repeated polling must not recreate input fields or discard unsaved edits. Actions are grouped in profiles; each credential selects one profile or none.

On a new event for this keypad, highlight its matching row for eight seconds and show a text badge, "Just detected", not color alone. Refresh the duration on another detection. Highlight concerns recognition, not permission or successful relay activation. Do not replay old history as a live detection on load, highlight other keypads, steal keyboard focus, or scroll away from an active edit. Retain the last detected label after the highlight fades.

Select a row to name it and choose its profile in an editor on this same device page. An unnamed detection opens with an editable default name derived from method and reference (`PIN 11`, `Fingerprint 12`, `NFC 1`, `Lock button`) as the actual input value, so users never have to invent one; saved names are kept on later detections. The editor checks Enabled for a newly detected credential with no saved mapping and keeps the saved state for existing mappings. Opening the editor or selecting a profile edits only the draft. Save applies authorization. The editor places Enabled directly below the name, followed by the profile select (with a summary of its actions and schedule), Single use and Save/Cancel; the profile select also offers "Default access of this keypad" (not for Lock), which keeps the saved credential on whatever the keypad's Default access currently is; an unsaved credential covered by Default access starts from that choice; the reused-ID lifecycle note is a collapsed disclosure and Delete mapping sits in a separated danger row shown only for saved mappings, and its confirmation says when Default access will then apply. New actions likewise suggest a name from type and output until the user edits it. Product UI examples contain no personal names. Use an explicit Save and show persistent success/error without clearing unsaved edits on failure. Unsaved edits require a navigation warning. Unknown/unconfigured credentials run nothing unless the keypad's Default access covers their type. Learning and editing are protected when local administration is enabled. Available actions must come from actual configured providers, not decorative or simulated controls; GPIO/MQTT providers are integrated; physical relay/MQTT outcomes still require hardware validation.

Put the enhanced-fingerprint warning beside the fingerprint's profile selection: "Enhanced fingerprints can report two IDs for one finger. Choose the same profile for both IDs." This belongs to credential configuration, not the keypad association wizard or a generic Activity notice. No mandatory grouping or extra cloud metadata integration.

## Navigation

Main navigation: Keypads, Profiles, Actions, Outputs, History, System (ADR-033, ADR-045). System groups Hardware, Wi-Fi and Access Point, MQTT, Authentication, Backup and Restore, Firmware and OTA, and Diagnostics (console plus the volatile last-12 keypad events) sections as mutually exclusive subpages (`#system/<section>`, side navigation on desktop, wrapped pills on mobile): only the selected section is shown, browser back/forward works and bare `#system` reopens the last section; `#system/ap` opens Wi-Fi & AP. The theme switch (Auto/Light/Dark) sits in the status bar and About is in Firmware. Old `#wifi`, `#mqtt` and `#hardware` links open the matching System section. An unconfigured controller opens System → Wi-Fi.

## Profiles

A compact table shows each profile's name, actions (with their condition when not "When authorized"), schedule and who uses it, with Edit per row and Add profile (up to 16). The editor has name, schedule, up to four actions each with When authorized / When denied / Always, and a related list of the credentials using the profile grouped by keypad (each keypad links to its page) plus "Default access of: …". Delete profile is refused while any credential or Default access uses it. Access schedules are managed on the same page. A profile without actions is valid and runs nothing.

## Outputs

A compact table shows name (and the actions using it), GPIO, polarity, logical ON/OFF and commanded HIGH/LOW, with Edit/Delete per row and Add output. Badges mark on, pulsing (with remaining time), disabled and fault states, updated live through SSE. The form has name, GPIO (unavailable pins disabled with their reason, including pins used by other outputs), polarity and Enabled. Deleting an output used by an action is refused naming that action. Mobile widths stack each row as labelled fields.

## Actions

A compact table shows name, type, target, parameters (pulse duration or the first 80 characters of the MQTT payload) and the target output's live state, with Test, Edit and Delete in each saved row. Test uses inline two-step confirmation (Test → Run now) without a modal, runs the saved action, and shows the outcome under the row with a note that it is recorded in history as a manual test.

## Hardware template

System → Hardware is a multiline editable JSON text field. Schema 4 owns board name/target, exposed/reserved GPIO and optional `led`/`button` roles. Null or omission leaves a role unassigned. It contains no outputs; a pasted template with outputs is rejected and the user is directed to the Outputs page. Actions selects output names and owns behavior and pulse duration. Users can paste, modify, load current settings and copy the text. Apply validates schema, target, capabilities, ownership and conflicts; unavailable pins return concrete reasons. It does not read files. Invalid input and revision conflicts retain the draft. Changed/removed wiring is made inactive with the old map before switching; unaffected output states/deadlines survive unrelated edits. Live status is read-only commanded state, not relay feedback. The generic SuperMini data has no outputs; never infer relay wiring from exposed pins. Do not claim Tasmota schema compatibility.

Actions may use ON/OFF/TOGGLE/PULSE (1–60000 ms for each pulse action) or MQTT. Same-output actions run in order; the last command wins. PULSE sets ON and restarts its deadline. ON/OFF/TOGGLE cancel any prior pulse timer. Manual Test runs only a saved action ID with the current revision and explicit confirmation, through the same executor and disabled/fault checks. It never executes form drafts and records history origin `manual_test`. Development and automated tests never actuate real access hardware.

## Removing a keypad

The individual keypad page offers Suspend keypad / Resume keypad with confirmation. A suspended keypad shows a "Suspended" badge on its page and in the keypad list; its events still appear (denied · keypad suspended), nothing runs and nothing is consumed. The individual keypad page offers Remove keypad with confirmation naming the device and MAC. Remove only the controller association, its local names/credential and Lock mappings, and its persistent history. Shared actions, GPIO definitions, other keypads, network settings and physical keypad credentials/account membership remain. Stop active relay outputs before committing the mapping change. A failed multi-store change reports an error and supports retry; mappings may already have been revoked. Reassociation uses a persisted increasing generation, including after removal of the last keypad.

## Dedicated association page

Account → select an account-matched nearby keypad → association progress → real event test → open the new keypad's page. Show friendly name plus secondary MAC. Keep the existing account membership checks and available cryptographic verification. This wizard associates hardware; it does not assign credential actions.

During account login show a prominent spinner and "Connecting to your SwitchBot account…" with a disabled/busy submission state. Replace the form with this explicit loading panel while the asynchronous worker runs, rather than clearing the password and leaving an apparently idle form. Never store the password in browser persistence. Keep the email on recoverable failure, clear the password and return to an enabled form with an inline error and retry. Distinguish network failure from rejected credentials using actual available backend results. Do not invent percentage progress or auto-retry key-changing association.

## Acceptance for implementation

- Two synthetic keypad cards have independent status; each opens an isolated detail page. Browser back/forward and direct navigation work.
- Same numeric reference on two devices highlights only the selected source; Lock and credential methods remain distinct. Repeated polling cannot prolong a highlight without a new event or overwrite editing.
- A new event highlights for eight seconds with text feedback; stale history/page reload does not simulate activity.
- Names and multi-action mappings save to the controller and survive reboot; unknown events do not activate outputs. Empty action configuration is explained honestly.
- Enhanced warning is visible at fingerprint/action assignment and absent from hardware association.
- Account login has an immediately visible busy state, no duplicate submissions, and recoverable errors; password fields never appear blank and idle during an ongoing request.
- Verify mobile/desktop, keyboard access, escaped user labels, authentication when enabled, and bounded device resources. Preserve Wi-Fi/settings during any authorized application-only update.

## Capacity, maintenance and history

Show the target's actual saved capacity (C3 64 credentials plus four Locks; ESP32 128 plus four), 16 profiles and 32 shared actions. Saved mappings outlive the separate 32-entry observation cache. Disabling an output/action preserves its definition; deleting an action reports the profiles using it. Deleting an output is rejected while a saved action references it, with the dependent action named; removing the board template is rejected while outputs exist. The per-keypad Revoke action disables its local credential/Lock grants for explicit revalidation after physical maintenance/reset, without claiming automatic reference-reuse detection.

History uses eight-entry source-scoped pages with next/previous navigation, explicit retention/pending-save/loss/storage status and truthful wall-time availability. Immutable names, action IDs and per-action outcome labels distinguish driver acceptance, ignored pulse, queued/dropped MQTT and failures; do not imply broker receipt or physical relay measurement. Export pages remain bounded. Primary compact backup supports validate-before-restore and preserves scope/target/revision errors. Hidden pages stop SSE/polling; visible fallback refresh and coalesced reads preserve dirty forms and credential-row focus.

## Optional hardware roles and settings restore

ADR-033 keeps LED/button roles in the template and outputs on their own page; old output-mode forms remain removed. Hardware loads the whole board template into one text field; telemetry preserves a dirty draft and original revision. Apply errors explain capability, reservation, role/output conflict or active ownership. No blanket strap/JTAG/UART ban. The C3 USB console protects 18/19 while leaving 20/21 available when otherwise unowned. Explain external bias and ROM/old-bootloader electrical limitations. The generic SuperMini template is never auto-applied and contains no outputs.

System accepts a redacted settings file into a review card; file selection changes nothing. Restore access after compatibility validation, or open Wi-Fi/AP/MQTT/administrator forms with the selected values and explicit Save. Prompt for missing passwords, including confirmation for AP/admin. A renamed administrator never inherits another identity's verifier implicitly. Network/auth changes can disconnect the browser, so apply them last. Show saved versus prepared sections separately; no full-clone or multi-store rollback claim. Refreshes preserve prepared/dirty SSID, username, broker and typed password together, including scan selections and delayed GETs. Closing the review leaves explicitly prepared forms unsaved, with an unload warning.
