**New title:** Optional web login: session cookie, API key, Host/Origin checks

**Branch:** st03psn:web-login (rewritten) → heishamon:main

---

**Depends on #<webserver PR>.** Only the second commit belongs here. I will rebase once that PR is merged.

Rewritten after the webserver change. The first version bound sessions to the client IP and had a list of addresses without login, because actions ran before the headers were read.

**Behaviour**
- Off until a web password is set (Settings → System, section Web login). Existing installations are unchanged.
- Browser: random 128-bit cookie `hmsession` (`HttpOnly; SameSite=Strict`), 30 min idle, 12 h max, 4 sessions.
- Programs: API key, sent as `Authorization: Bearer <key>`. Stored as SHA-256, shown once.
- Password: PBKDF2-HMAC-SHA256 with salt. Changing it, removing it, the API key and host names all need the current password.
- Routes: one table, deny by default. A CI test fails if a route has no entry.

**Always on, also without a password**
- Requests that change something must name the device in `Host` (IP, hostname, hostname.local or a configured name). `Origin` must match when sent. Protects against other web sites and DNS rebinding.

**Brute force:** per-address backoff 1 s to 5 min after 3 failures, plus a global budget of 10 checks, refilled by one every 3 s. Addresses that logged in within the last 7 days are not held back by the global budget (they keep their own backoff); a valid session or the right API key is never blocked.

**Your open question (read access with login on):** no. `/json` and `/getsettings` show the configuration. Scripts send the API key. The HA integration reads via MQTT and is not affected.

**Other:** ArduinoOTA runs only while the login is off and its password is not `heisha`. Recovery: factory reset via the boot button.

**Tests:** `tests/webauth`, 745 checks per buffer size in CI, including bypass attempts from three reviews.

**Hardware:** ESP32-S3 tested. ESP8266 built in CI only.

**Not covered:** MQTT, Modbus TCP. Traffic is still clear text, HTTPS see #1128.
