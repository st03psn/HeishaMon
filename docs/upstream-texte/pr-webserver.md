**Title:** Webserver: read all headers before handling a request

**Branch:** st03psn:upstream-webserver → heishamon:main

**Submitted:** heishamon/HeishaMon#1145 (2026-12-02)

---

**Part of a series: securing the web interface, up to HTTPS on the ESP32-S3**

Today anyone on the network can change settings, send commands or flash firmware through the web interface. The goal of this series is an optional login and, on the ESP32-S3, HTTPS. Each step is a separate PR that builds on the previous one, so it can be reviewed on its own:

1. **Webserver: decide about a request before handling it** ← this PR
2. Optional login for the web interface and the HTTP API — #1123 (will be rebased onto this PR)
3. Setup hotspot only on request — planned
4. HTTPS for the web interface, ESP32-S3 only — planned, see question in #1128
5. Publish the web access state on MQTT — planned

This PR changes no behaviour for users. It only moves the point where the firmware decides about a request, so that steps 2–5 can check Host, Origin, Cookie or Authorization *before* anything happens.

---

Today `webserver_cb()` gets the URL and query arguments before the headers are read. Actions such as `/command` or `Update.begin` can start before Host, Origin, Cookie or Authorization are known.

**Change**
- The request line and headers are read first. The callback gets one `WEBSERVER_CLIENT_REQUEST` event and returns accept, reject or close.
- Query arguments, body, websocket upgrade and route actions only run after accept.
- No policy yet: every request is accepted, so the web interface behaves as before.

**Fixes found by the new test**
- Multipart parser hung or returned wrong values for some TCP splits (rewritten as a streaming parser).
- `websocket_read()` read and wrote past the received data for a frame claiming more bytes.
- A callback returning -1 never closed the connection (`uint8_t ret == -1`).

**Other changes**
- Query arguments now arrive whole (up to 1 KB), so values that were short before can be long: the dallas alias and the firmware MD5 are formatted with `snprintf` and checked instead of going into fixed buffers.
- Websocket upgrade only on `/ws` (also the old `MozWebSocket` fallback in the page).
- `Access-Control-Allow-Origin: *` removed.
- Too long path (128 B), query (1 KB) or headers (4 KB) close the connection.
- `AGENTS.md`: describes the new request flow and the test.

**Tests:** `tests/webserver` compiles the real `webserver.cpp` with g++ (ASan/UBSan) for both buffer sizes and feeds each request split at every offset. 98 checks per size, run in CI.

**Hardware:** tested on an ESP32-S3 together with the web login (#1123). ESP8266: built in CI only, not tested on hardware.
