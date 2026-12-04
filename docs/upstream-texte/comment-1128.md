To make the HTTPS question easier to judge, here is the whole plan. HTTPS only makes sense once requests can be checked before they are handled and a login exists, so it comes as a series of small PRs:

1. Webserver: decide about a request before handling it — #1145
2. Optional login for the web interface and the HTTP API — #1123
3. Setup hotspot only on request — planned
4. HTTPS, ESP32-S3 only (ESP8266 unchanged) — planned, after your answer here
5. Web access state on MQTT — planned

Each step builds and is tested on its own. Happy to change the order or drop steps you don't want.

---

An implementation is ready on [`st03psn:upstream-https`](https://github.com/st03psn/HeishaMon/tree/upstream-https), one commit on top of #1145 and #1123 (as they are now). I will open the PR only if you want HTTPS.

**Design**
- ESP32 only, off by default. Not compiled for ESP8266.
- No second server. The existing webserver also listens on 443. TLS connections use normal client slots (max 3) and pass the same `webauth_request` checks.
- Self-signed ECDSA P-256 certificate created on first start. Own certificate can be uploaded. The page shows the SHA-256 fingerprint.
- Plain HTTP while HTTPS runs: On / Redirect (browser pages to HTTPS, API stays on HTTP) / Off. The setup hotspot always stays on HTTP.
- One handshake step per `loop()` pass, max 6 full handshakes per 10 s, session resumption. TLS buffers in PSRAM.

**Your questions**
1. HTTPS at all: I suggest it as opt-in on ESP32. Without it the password and API key are sent in clear text.
2. Refactor of `webserver.cpp`: the refactor is #1145. CurlyMoo's structure stays: same slots, send list and callback.
3. Second port with its own setting: fixed port 443, two settings (HTTPS on/off, HTTP mode).
4. ESP8266: unchanged and supported, no HTTPS (about 40 kB RAM per TLS connection).

**Tests:** `tests/https` builds mbedtls 3.6.6 (the ESP32 core's version) and checks certificates, upload checks and a stepped TLS connection against Python's `ssl`.

**Hardware:** the same code runs on my ESP32-S3 as part of a larger build; this branch on its own is built and tested in CI only. Not tested on ESP8266 (no HTTPS there, built in CI only). I have not measured the timing of the final version yet.
