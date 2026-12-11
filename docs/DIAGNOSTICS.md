# Diagnostics and persistent access history

Current native integration is described by ADR-025/029. Diagnostics and access history are separate best-effort sinks; neither can authorize an action or block the local access path. Actual evidence is in IMPLEMENTATION_STATUS.md.

## Fixed diagnostic console

The GPL BBB ring/cursor and SSE subsets are deliberately reused with notices in THIRD_PARTY_NOTICES.md and PROVENANCE.md P-012/P-028. The console accepts audited fixed codes and monotonic time, never arbitrary printf text, credential values, secrets or frames. It does not intercept all SDK/library logs; those still require independent redaction review.

A rejected Keypad Touch frame writes one fixed line naming its category (time limit, exchange step, header, length, poll limit, poll or action authentication, unsupported command, internal), never its contents ([following credentials](evidence/TOUCH_FOLLOWING_CREDENTIALS.md)).

The RAM ring retains 48 lines of up to 160 text bytes and serves batches of eight. Short native critical sections contain no I/O/heap/flash. Oldest records overwrite; sequence exhaustion stops recording. SSE binds cursors to boot identity, reports gaps, permits one viewer, reconnects after 30-second streams and closes on auth changes. Hidden-page clients stop their viewer/polling. Diagnostic timestamps are uptime, not invented wall dates. Real SSE was previously observed; host tests cover ring bounds/cursors/concurrency. This is not native latency or complete logging-privacy proof.

## Structured access history

Default retention is 32 records; 64/128 require NVS headroom, including both compact access banks and replacement slots. Per ADR-039 retention needs no RAM: pages are read from NVS through a 1,024 B slot index and one temporary page buffer. An eight-item zero-wait queue feeds a lower-priority worker; full queues increment loss. The worker writes per-record circular NVS slots shortly after they are queued, keeping failed writes queued for retry, independently of the decision/output mutex. Explicit maintenance can flush; sudden reset may lose pending records. Slot replacement precedes expiry pruning. Clear/retention/persistence serialize, and original-event cutoffs prevent old queued records reappearing after a source clear.

A clear or retention change publishes its new history view in RAM only when the NVS batch succeeds. On failure the previous records, retention and cutoffs stay in effect, and a pending ordinary save can still proceed. Items still queued follow the ordinary batch schedule. A successful clear filters queued events at its original cutoff. Each operation attempts one NVS batch. The per-key store can still contain partial writes after an error.

Each record contains source/generation, normalized reference, boot/sequence, decision, immutable label/action summary, up to four action IDs and executor outcomes, uptime and wall-time validity. Outcomes distinguish not-run/applied/ignored/queued/dropped/provider-failed/fault-skipped; neither applied nor queued proves physical delivery. Unknown wall time remains uptime. The summary is bounded to 96 bytes; IDs/outcomes preserve individual native assignments when names do not all fit. No PIN/NFC contents, passwords, tokens, keys, confidential frames or MQTT payloads enter history.

Wire v2 slots are 248 bytes; v1 232-byte slots remain readable with unknown action IDs/outcomes. RAM records are 232 bytes. GET pages contain eight newest-first entries with source filter, offset/next offset, retention, queue-loss, pending-save and storage-error fields. Export reads successive pages; live history can change while paging. Source removal purges persisted source history after access revocation and preserves other devices. Ordinary NVS and CRC provide no physical protection or tamper authentication.

Pure sanitizer tests cover retention/eviction/immutable records, v1/v2 codecs, outcomes 0–6, corrupt/truncated data and source purge. Native host harnesses exercise manifest/legacy/error headroom and inject failures into history batches to check RAM state and the next flush. Native flash wear, interrupted batches, maximum populated retention under concurrent services and power-cut behavior remain acceptance work.
