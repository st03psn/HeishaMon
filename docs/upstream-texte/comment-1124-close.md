Superseded by the new version of #1123.

With the login on, `POST /firmware` needs the session or the API key like every other route, and `Update.begin` only runs after that check. A separate update password is no longer needed.

Your four questions:
1. Password on web firmware update: yes, the login itself, while it is on.
2. OTA password or separate one: neither. ArduinoOTA only runs while the login is off and its password is not `heisha`.
3. Only with login on: yes. Without a web password there is nothing to check.
4. Address list: removed. The HA integration sends the API key.
