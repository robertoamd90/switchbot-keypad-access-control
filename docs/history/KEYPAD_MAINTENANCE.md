# Physical keypad credential management research

**Current scope: NO-GO (ADR-034). Technical feasibility: inconclusive.** Use the SwitchBot app to manage credentials stored on the physical Keypad Touch. SKAC manages local credential references and action mappings.

## Hardware evidence

The owner-authorized read-only experiment ran on a paired SwitchBot Keypad Touch and an ESP32 Relay AC X2. The first attempt stopped at an unexpected session-opening reply. A subsequent attempt stopped at BLE connection. The final attempt reached the session-opening exchange and received a four-byte reply with clear status 2. The status was unauthenticated and gave no specific reason. The test stopped before sending any NFC occupancy request. **Zero slots were checked and zero occupancy replies were verified.** This leaves both shared-key read feasibility and the account-key requirement unresolved. [Experimental branch hardware record at `1a10ee0`](https://github.com/robertoamd90/switchbot-keypad-access-control/blob/1a10ee01097fae8fbfeca01972756190d4f04869/docs/NFC_OCCUPANCY_BENCH.md)

## Reference evidence

SKAC's stored slot `0x88` shared key is distinct from the transient account-derived provisioning key. The [pinned opensb reference](https://github.com/MyrikLD/opensb/tree/82febe1d71b8aaf646337a823bc46e7c07b6a7c0) describes a maintenance flow using the account-derived key and skips GCM reply-tag verification. Its source provides interoperability context. No opensb implementation was imported. See [provenance P-034](../PROVENANCE.md#p-034--credential-maintenance-source-facts).
