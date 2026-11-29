**Title:** Optional HeishaMon API key and HTTPS with pinned certificate

**Branch:** st03psn:upstream-api-key-https → kamaradclimber:main

---

HeishaMon gets an optional web login (heishamon/HeishaMon#1123) and HTTPS on ESP32 (#1128). The integration uses HTTP only for the reboot button (`GET /reboot`) and the firmware update (`POST /firmware`). Both fail on a board with a login. Everything else uses MQTT and is not affected.

**New options** (Configure). Nothing changes until something is entered.
- **API key:** 32 hex characters. Sent as `Authorization: Bearer` for reboot and firmware update.
- **Use HTTPS** + **certificate fingerprint (SHA-256):**
  - With a fingerprint, the board's self-signed certificate is pinned via `aiohttp.Fingerprint`.
  - Without one, the certificate is checked against the CAs Home Assistant trusts.
  - No unverified mode, no fallback to HTTP, no redirects.

**Errors:** missing key (401), fingerprint mismatch and failed CA check give translated messages that say what to do.

**Also changed:** reboot and update now use HA's shared client session instead of a new session per request. Most of the `update.py` diff is re-indentation.

**Tests:** 93 pass (38 new): key and fingerprint validation, options flow, headers, `ssl` argument, certificate errors.

**Not tested** against a real board. No diagnostics redaction (repository has no `diagnostics.py`).
