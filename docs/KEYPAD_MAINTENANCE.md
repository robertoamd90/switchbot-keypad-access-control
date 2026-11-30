# Keypad credential maintenance evidence

Status: source-inspected at a pinned third-party revision; no keypad maintenance command was sent. These are library implementation facts, not verified firmware guarantees.

## Source and license

- Repository: [MyrikLD/opensb](https://github.com/MyrikLD/opensb/tree/82febe1d71b8aaf646337a823bc46e7c07b6a7c0), commit `82febe1d71b8aaf646337a823bc46e7c07b6a7c0`.
- License file: [`LICENSE`](https://github.com/MyrikLD/opensb/blob/82febe1d71b8aaf646337a823bc46e7c07b6a7c0/LICENSE), Git blob `cdde57d8c8cc808e2b1d0e795f4b5fc37ebe9823`; MIT, copyright 2026 Yorsh Siarhei. Package metadata also declares MIT and includes `LICENSE`.
- Relevant keypad paths: `packages/opensb-keypad/src/opensb/keypad/{device.py,frames.py,replies.py,models.py,const.py,enums.py}`.
- BLE/session paths: `packages/opensb-core/src/opensb/ble/{models.py,session.py,crypto.py,transport.py,replies.py,const.py,enums.py}`.
- Pin-specific links: [frames.py](https://github.com/MyrikLD/opensb/blob/82febe1d71b8aaf646337a823bc46e7c07b6a7c0/packages/opensb-keypad/src/opensb/keypad/frames.py), [device.py](https://github.com/MyrikLD/opensb/blob/82febe1d71b8aaf646337a823bc46e7c07b6a7c0/packages/opensb-keypad/src/opensb/keypad/device.py), [replies.py](https://github.com/MyrikLD/opensb/blob/82febe1d71b8aaf646337a823bc46e7c07b6a7c0/packages/opensb-keypad/src/opensb/keypad/replies.py), [session.py](https://github.com/MyrikLD/opensb/blob/82febe1d71b8aaf646337a823bc46e7c07b6a7c0/packages/opensb-core/src/opensb/ble/session.py).
- No source, tests, assets, or literal frame examples were imported. Package metadata requires Python >=3.14; this is evidence only, not an ESP-IDF dependency recommendation.

## Source-described command behavior

Command-body fields below are the logical plaintext supplied to the library's encryption wrapper. The logical command starts with marker bytes `0x57, 0x0f`; the wrapper leaves the first `0x57` clear, then places key ID and two nonce bytes in its outer four-byte header, encrypting the logical command from byte 1 onward. Thus the group/category/subcommand/arguments below are plaintext codec fields but are encrypted on the wire. They are not a raw captured frame. Reply offsets below are after library decryption and include the status byte at offset 0.

| Operation | Source-described fields and behavior | Evidence limits |
| --- | --- | --- |
| PIN list | After marker, logical fields are read group `0x53`, password category `0x02`, subcommand `0x01`, slot, trailing zero. Iterate individual slots (default scan bound 100). | Not a bulk listing command. Slot bound is library default, not verified device capacity. |
| PIN reply | Parser requires an accepted status and at least 4 bytes. Offset 1 is ignored; offset 2 is type; offset 3 is digit count; digits start at offset 4, followed by start/end timestamps. Count zero means empty. | Parser does not validate an operation echo at offset 1. Its 17-byte cap truncates the final timestamp byte for a six-digit entry; timestamp then has 256-second granularity. Raw PIN bytes must be discarded after use. |
| PIN add | Write group `0x52`, password category `0x02`, add subcommand `0x02`. Payload order: requested slot (`255` means automatic), type, digit count, then one decimal value per digit (not ASCII character bytes). | Source validates nonempty decimal input but does not establish firmware-supported PIN lengths/types. |
| PIN add chunks | Data is divided into 11-byte chunks. Each chunk carries a header with total chunk count in its high nibble and zero-based chunk index in its low nibble; all chunks use one encrypted session. | Builder rejects more than 15 chunks. This is a framing bound, not a manufacturer PIN-length limit. |
| PIN add reply | Parser expects successful status and at least 3 bytes; allocated slot is at decrypted reply offset 2. | Physical allocation and slot reuse behavior unverified. |
| PIN remove | Write/password subcommand `0x05`; request carries the slot. | High-level source sends the request but discards the returned response; it does not validate a deletion result. Do not claim confirmed deletion from this API. |
| NFC list | Existence request fields after marker: read group `0x53`, NFC category `0x03`, subcommand `0x01`, slot. Packet request replaces the subcommand with `0x02` and appends slot and packet index. Packet reply offset 1 is packet count, offset 2 is zero-based packet index, and data starts at offset 3. Library sweeps slots 0–99 and reassembles opaque card bytes. | Existence parser treats status `2` as absent; otherwise it requires an accepted status. It checks no opcode echo or other payload. Packet parser requires accepted status and at least 3 bytes, but does not verify echoed slot/index. Slot bound and card formats are not verified across firmware. Do not log or export raw card data. |
| NFC mutation | The library has add/delete paths. Its add `force` option can overwrite contents of an existing card. | `force` is explicitly excluded: it is destructive to existing card contents. No NFC mutation should be implemented from this note alone. |

Password types named by the source are permanent `0`, time-limited `1`, one-time `2`, urgent `3`, interval `4`, and test `5`. Meanings/acceptance for interval and test are unknown. Time ranges use big-endian 32-bit start/end fields; source requires start not exceed end. Fifteen 11-byte chunks leave at most 162 digit bytes after the three-byte slot/type/count header; this is only the frame-builder ceiling, not an accepted PIN length. A safe initial scope is read-only listing and explicitly permanent PIN add/remove only, with device-specific behavior left unclaimed.

The common command prefix uses marker bytes `0x57 0x0f`; the source distinguishes write group `0x52` and read group `0x53`. Do not treat this note as a complete command specification.

## Replies and session handling

- The BLE transport writes a GATT characteristic and awaits a notification; its default response timeout is 8 seconds.
- Session commands use the negotiated encrypted session. Chunked requests remain in that session; the library advances its GCM sequence per chunk.
- The reply wrapper decrypts and reads status at offset 0. Generic send retries once for statuses classified as stale. The `check` helper accepts status `1` and `6`, and rejects other statuses; list/add parsers use success checks.
- In the source GCM path, response decryption deliberately does not verify the reply authentication tag: the device supplies only two tag bytes. Therefore decrypted reply fields/status are not authenticated under GCM by this implementation. The CTR path also does not provide reply authentication. This is a source limitation, not a claim about uninspected firmware behavior.
- PIN and NFC delete wrappers do not call the response checker, so their returned bytes do not establish a success ACK. Any independently implemented mutation must inspect and test the actual response contract before reporting success.
- Handshake key model is device MAC, one-byte key ID, and 16-byte AES key. This describes the library interface, not a guarantee that every credential or firmware supports maintenance commands.

## Fit with SKAC and open evidence

- SKAC pairing stores a per-device MAC and 16-byte locally generated shared key (`components/touch_manager/touch_store.h`); provisioning writes it to key slot `0x88` (`components/touch_manager/touch_pair.c`). Runtime SKAC also uses key ID `0x88` (`components/skac_touch/skac_touch.c`). This structurally fits the library's key model.
- The saved shared key is distinct from the temporary account communication key used during provisioning. Whether the keypad accepts maintenance operations under the stored `0x88` key is physically unverified; no maintenance command was sent.
- Still unknown: accepted PIN lengths/types per firmware, deletion ACK semantics, slot reuse after removal/reset/re-enrollment, NFC payload meaning and firmware support, and whether the source parser's reply assumptions match the paired hardware.
- Raw PINs and NFC/card bytes are credentials: discard after the required local mapping operation; never put them in logs, history, diagnostics, exports, or backups.
- Read-only PIN/NFC codec work can proceed as an independently authored implementation with synthetic tests against these documented layouts. Permanent PIN framing is source-described, but mutation success and slot lifecycle cannot yet be asserted. NFC force mode and UI/command integration remain out of scope pending further evidence.

## Experimental independent codec

`skac_keypad_maintenance` implements logical PIN-read/NFC-occupancy/PIN-delete bodies, indexed permanent-PIN chunks with actual last-packet length, and nonsecret metadata parsing with reply-buffer wiping. Public synthetic host tests pass, and object compilation succeeds with both existing target toolchains. The component has no live BLE transport, web endpoint, PIN/card store, output action or delete-success claim, and was not linked into the development application image. Native maintenance and device acceptance remain unfinished.

The separate temporary experimental branch now connects only the NFC occupancy codec to the existing central BLE adapter and paired shared key, with supported reply-tag verification preserved. See [NFC_OCCUPANCY_BENCH.md](NFC_OCCUPANCY_BENCH.md) for scope, interpretation and preparation evidence. No hardware maintenance request has yet been sent; development-branch integration and credential mutations remain outside this experiment.
