# Keypad configuration UX

Accepted maintainer requirements. This governs the implemented prototype flow; current validation and remaining physical acceptance are recorded in IMPLEMENTATION_STATUS.md. Persistent credential names and action assignments are now integrated.

## Keypads overview

Each registered keypad has one self-contained card: friendly name, model/MAC, its own connection/readiness state, battery and reading age, last detected event, and an Open keypad action. Add keypad opens a dedicated association page. Do not show a singleton keypad status or battery-refresh control outside a device card. Controller Wi-Fi/AP status may remain global.

## Individual keypad page

Show a back link, the selected keypad name/MAC/status, and its credentials/events only. Persisted known credentials remain listed across reloads. The latest 32 observed supported references appear as unconfigured entries, evicting oldest unsaved observations; observing one never grants access. Discovery here means presenting a credential to the keypad, not assuming BLE can enumerate every stored fingerprint/PIN/NFC entry.

A credential row shows method, native reference, user-assigned name, configured actions and last detection. Include Lock as a separate event. Use a stable device/generation/method/reference key; repeated polling must not recreate input fields or discard unsaved edits. Support multiple explicitly selected actions, each shown by meaningful name and type.

On a new event for this keypad, highlight its matching row for eight seconds and show a text badge, "Just detected", not color alone. Refresh the duration on another detection. Highlight concerns recognition, not permission or successful relay activation. Do not replay old history as a live detection on load, highlight other keypads, steal keyboard focus, or scroll away from an active edit. Retain the last detected label after the highlight fades.

Select a row to name it and assign one or more actions in an editor on this same device page. Use an explicit Save and show persistent success/error without clearing unsaved edits on failure. Unsaved edits require a navigation warning. Unknown/unconfigured credentials have no actions by default. Learning and editing are protected when local administration is enabled. Available actions must come from actual configured providers, not decorative or simulated controls; GPIO/MQTT providers are integrated; physical relay/MQTT outcomes still require hardware validation.

Put the enhanced-fingerprint warning beside fingerprint-to-action assignment: "With enhanced fingerprint recognition, one finger can produce two IDs. Detect both IDs and assign them to the same action or actions." This belongs to credential/action configuration, not the keypad association wizard or a generic Activity notice. No mandatory grouping or extra cloud metadata integration.

## Hardware template

Hardware → Board template is a multiline editable JSON text field describing board name, target, exposed pins, reserved pins and optional `led`/`button` objects with GPIO/polarity (schema 2), with no output/actions/pulse fields. Null or omission means unassigned; edit/remove roles in this same text and Apply. Hardware separately configures logical output wiring. Actions selects these named outputs without GPIO selection. Pin choices are constrained by the applied board and chip; no board template means no relay pin choices. Users can paste, modify, load current settings and copy the text. Apply validates schema, target, capabilities and conflicts; it does not read files. Invalid input and revision conflicts retain the draft. Successful application stops outputs and disables affected GPIO assignments for review. Do not claim Tasmota schema compatibility.

## Removing a keypad

The individual keypad page offers Remove keypad with confirmation naming the device and MAC. Remove only the controller association, its local names/credential and Lock mappings, and its persistent history. Shared actions, GPIO definitions, other keypads, network settings and physical keypad credentials/account membership remain. Stop active relay outputs before committing the mapping change. A failed multi-store change reports an error and supports retry; mappings may already have been revoked. Reassociation uses a persisted increasing generation, including after removal of the last keypad.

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

Show the target's actual saved capacity (C3 64 credentials plus four Locks/68 rules; ESP32 128 plus four/132) and 32 shared actions. Saved mappings outlive the separate 32-entry observation cache. Output/action enable controls preserve their definitions; delete reports concrete dependent assignments. The per-keypad Revoke action disables its local credential/Lock grants for explicit revalidation after physical maintenance/reset, without claiming automatic reference-reuse detection.

History uses eight-entry source-scoped pages with next/previous navigation, explicit retention/pending-save/loss/storage status and truthful wall-time availability. Immutable names, action IDs and per-action outcome labels distinguish driver acceptance, ignored pulse, queued/dropped MQTT and failures; do not imply broker receipt or physical relay measurement. Export pages remain bounded. Primary compact backup supports validate-before-restore and preserves scope/target/revision errors. Hidden pages stop SSE/polling; visible fallback refresh and coalesced reads preserve dirty forms and credential-row focus.

## Optional hardware roles and settings restore

ADR-031 supersedes the separate role selectors/Save/remove flow from ADR-030. Hardware loads actual board/role state into the one template text field; telemetry preserves a dirty draft and original revision. Relay selectors show declared unavailable pins and reasons (capability, board reservation, role/output conflict, actual memory/driver ownership), not a hidden firmware subset. No blanket strap/JTAG/UART ban. The C3 USB console protects 18/19 while leaving 20/21 available when otherwise unowned. Explain external bias and ROM/old-bootloader electrical limitations; the recovery role retains its three-second AP-only action. A supplied template is never auto-applied or used to enable roles silently.

System accepts a redacted settings file into a review card; file selection changes nothing. Restore access after compatibility validation, or open Wi-Fi/AP/MQTT/administrator forms with the selected values and explicit Save. Prompt for missing passwords, including confirmation for AP/admin. A renamed administrator never inherits another identity's verifier implicitly. Network/auth changes can disconnect the browser, so apply them last. Show saved versus prepared sections separately; no full-clone or multi-store rollback claim. Refreshes preserve prepared/dirty SSID, username, broker and typed password together, including scan selections and delayed GETs. Closing the review leaves explicitly prepared forms unsaved, with an unload warning.
