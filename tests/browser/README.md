# Embedded UI regression

Run `node tests/browser/lifecycle.mjs` with Node.js 22+ and Python 3. Set `CHROME_BIN` when Chrome is not at the platform default path. The test launches an isolated headless Chrome profile and a loopback-only synthetic API, then closes/removes them. It never contacts a controller or changes system Wi-Fi.

It exercises the actual embedded HTML: streamed configuration envelopes, stable credential rows, unsaved forms, history paging/outcomes, runtime template drafts, disabled action requests, MQTT delivery feedback, optional peripheral editing/removal, reviewed settings/password re-entry, late GET/draft identity preservation, disabled authentication after mismatched hidden drafts, and mobile layouts. The API fixture is synthetic; backend correctness is tested separately by the host/native integration suites. No browser USB flash or physical relay validation is implied.
