# Bounded diagnostic console

Status: adapted GPL-licensed BBB ring buffer is implemented and connected to fixed boot diagnostics. No HTTP/SSE endpoint exists yet. This console is separate from structured access history, which is not implemented.

## Provenance and security scope

Adapted source and license audit: THIRD_PARTY_NOTICES.md and PROVENANCE.md P-012. The upstream bounded ring/cursor implementation is deliberately reused; it is not presented as independent new code. The native SDK logging hook is removed. The only public record input is an audited enum plus local monotonic time; no arbitrary text, format strings, account/PIN/credential values, keys, tokens or raw protocol frames can be passed to the ring. Adding a diagnostic code requires reviewing its fixed message. Do not add a generic string overload to support library log capture.

The firmware still uses ordinary SDK serial logging for fixed boot messages; this console does not capture or export the entire library log stream. Future network/admin/protocol code must separately ensure SDK/third-party logs never expose secrets. A fixed-code sink is not a complete end-to-end redaction audit.

## Bounds, cursors and concurrency

RAM only: 48 retained lines, 160-byte text capacity, uint64 sequence plus code and monotonic time metadata. Oldest lines are overwritten at capacity. Native writes/read batches use a short FreeRTOS critical section; host tests use a pthread mutex. No heap, flash or network operation occurs under the lock; maximum read batch is eight records even if callers request more. Do not call from an ISR or hold this lock while invoking other components. Sequence exhaustion stops new recording rather than wrapping.

Cursor denotes the next sequence to fetch. Zero requests the currently retained snapshot; subsequent calls drain up to eight records. A nonzero cursor older than retention or beyond the current sequence resets to the oldest retained record and reports a gap. Cursor/time belong to this boot/ring instance; future SSE must bind cursors to boot ID, authenticate clients, limit connections and handle backpressure separately. Sequence is the diagnostic ordering authority; concurrently captured timestamps are not guaranteed to arrive in causal order. No wall-clock time is invented.

## Evidence and limitations

Independent host tests exercise empty/invalid input, message/metadata selection, full ring eviction, read caps, old/future/zero cursors and four concurrent producers. ASan/UBSan tests verify memory/arithmetic behavior; these are not a substitute for ThreadSanitizer or native interrupt/latency measurements. Native ESP32/C3 builds validate FreeRTOS adapter compilation. No hardware was flashed, no streaming client attached, and no access decision/action depends on this ring. Resource use, SSE behavior and full logging privacy need later integration review.
