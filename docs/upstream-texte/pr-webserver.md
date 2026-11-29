**Title:** Webserver: read all headers before handling a request

**Branch:** st03psn:upstream-webserver → heishamon:main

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
- Websocket upgrade only on `/ws`.
- `Access-Control-Allow-Origin: *` removed.
- Too long path (128 B), query (1 KB) or headers (4 KB) close the connection.

**Tests:** `tests/webserver` compiles the real `webserver.cpp` with g++ (ASan/UBSan) for both buffer sizes and feeds each request split at every offset. 98 checks per size, run in CI.

**Hardware:** ESP32-S3 (as part of #1123). Not tested on ESP8266, built in CI only.

Base for #1123 and #1128.
