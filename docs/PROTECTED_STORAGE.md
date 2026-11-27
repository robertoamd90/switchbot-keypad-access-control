# Protected owner persistence

> Deferred optional protected-store documentation under ADR-019. Native guards described below remain actual code behavior, not V1 requirements. Ordinary NVS is permitted; mandatory encryption/key/eFuse provisioning and USB ownership are superseded. Do not make AP/web depend on this component.

Status: initial typed owner store implemented; no device was flashed or provisioned. This is an internal storage boundary, not an ownership service, credential export, reset utility or general secret vault. See ADR-016 and IMPLEMENTATION_STATUS.md for validation results and limits.

## Ownership and failure semantics

`skac_owner_store` holds one authoritative owner snapshot. A single storage task/facade owns reads and writes; it must serialize updates and must never run on the local access path. It accepts only the already-reviewed internal password record, validates its version/cost/nonzero salt/verifier and compares an expected generation before saving. Initial generation is one; generation cannot wrap. A new owner record is not an externally writable configuration object.

The backend must atomically replace and durably commit one blob per write. Save reads the current record, checks the generation, writes and compares the exact readback using the crypto library. Any error can leave old or new durable state: lock administration, reload and explicitly reconcile before applying/retrying. There is no older-copy fallback. Missing data is distinct from corrupt/unreadable data, but **neither permits network claiming**. An authorized physical ownership coordinator is still required and is not implemented here. Internal auth session invalidation and explicit error reconciliation are now implemented in skac_owner_admin (AUTHENTICATION.md); runtime/physical crash validation remains integration work; do not wire this low-level save directly to an endpoint.

Protection is checked before reading, before writing and before readback. A failed protection check cannot redirect a record to ordinary configuration. Temporary wire/snapshot/key buffers are explicitly zeroized. Successful load transfers sensitive material to the caller, which must wipe it after use. Records and backend functions must never be exposed through backups, REST, diagnostic formatting, worker jobs or shell arguments.

## Record format

Internal format v1 is 92 bytes, explicit little-endian: four-byte SKOW discriminator; one-byte format version and three zero reserved bytes; eight-byte generation; four-byte KDF version; four-byte iterations; 32-byte salt; 32-byte verifier; four-byte CRC32 over the preceding 88 bytes. No C struct/padding is persisted. Exact length, canonical fields, supported KDF and cost bounds are mandatory. CRC detects accidental damage, not adversarial tampering. It is not a MAC and does not provide replay protection.

## Native backend and platform evidence

The native adapter requires runtime flash encryption, an encrypted 4 KB `nvs_keys` partition and a separate `secrets` NVS partition. It reads existing keys and explicitly opens encrypted NVS; it never generates keys, erases flash or programs eFuses. A generic unprovisioned device returns unsupported with administration closed. Startup only probes/loads/wipes the record; no owner/session or network listener starts.

Espressif documents XTS-AES NVS, flash-encryption-protected key storage and explicit secure initialization without automatic key generation in its [v6.0.3 NVS encryption guide](https://docs.espressif.com/projects/esp-idf/en/v6.0.3/esp32/api-reference/storage/nvs_encryption.html). These are confidentiality mechanisms, not AEAD or full physical rollback protection.

Source inspected at ESP-IDF `76f5dedd9950a3012fee8fb7d5586df21fc67802`:

- `components/nvs_flash/CMakeLists.txt` and `src/nvs_partition_lookup.cpp`: the native explicit encrypted-partition path is compiled even without the default-partition encryption option. Ordinary `config` initialization does not secure a different partition.
- `src/nvs_api.cpp`: default `nvs_flash_init()` may generate keys; SKAC does not call it. `nvs_flash_read_security_cfg` reads/validates existing keys.
- `src/nvs_partition_manager.cpp`: secure initialization can return success for an already-initialized plain partition. The adapter exclusively deinitializes `secrets` at first startup before opening it securely. No other component may initialize, deinitialize or access that partition outside this owner. Native concurrent reopening is prohibited by contract, not isolated against compromised firmware.

Encryption alone does not authenticate firmware, stop a physical relay bypass or prevent restoring a previous valid flash image. Native protection/provisioning, Secure Boot, key lifecycle, recovery and physical-threat claims require separate target/revision review. This code supplies no installation/provisioning instructions that burn security fuses. HMAC key protection is a possible future separately-reviewed alternative, not an automatic fallback. Network/TLS/pairing secrets are not yet covered by a persistence schema.

## Development partition transition

`4m-dev-v2` reserves `nvs_keys` and `secrets`, moves OTA metadata and the first app slot, and gives each app 0x1d0000 bytes. It remains a 4 MB development hypothesis with two app slots and spare flash, not a production layout. It enables no flash-encryption/Secure-Boot provisioning defaults. Encrypted partition flags alone do not establish protection.

This layout is incompatible with `4m-dev-v1`; no OTA migration is supported and no firmware was deployed by this project. Do not overwrite a device running the earlier layout without a separate reviewed lab recovery plan. The build wrapper includes profile in its isolated output path so an old cached sdkconfig cannot silently retain the previous partition file. Build and future release compatibility must identify SoC, flash size and layout.

## Acceptance and remaining validation

Scoped software acceptance: reject unprotected IO before any record access; reject malformed/unknown/weak records without changing caller output; detect stale generations and write/readback errors; distinguish absent/corrupt state; no erase, generation wrap or old-record fallback. Host tests use synthetic atomic storage and fake protection only. They do not prove native encryption or power-loss atomicity. Native compile/link coverage is separate from execution.

Required later: authorized physical provisioning, actual encrypted reads/writes and key-loss behavior, wrong/erased keys, full/corrupt NVS, power cuts at write/GC/commit boundaries, auth generation/session coordination, recovery/reset that cannot expose claiming, flash-image restoration and production security-profile review. The browser appliance journey remains incomplete while secure initial ownership/key provisioning and TLS trust are unresolved.
