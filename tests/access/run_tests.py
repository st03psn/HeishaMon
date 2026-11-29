"""Host test of the retained MQTT access state topics (<base>/access/...).

1. Cuts publishAccess() out of HeishaMon/HeishaMon.ino, builds it with
   test_access.cpp against small stubs (g++, no Arduino toolchain) and runs
   it: exact topics and payloads, retained, published on connect (force), on
   every change of login / HTTPS state / HTTP mode / fingerprint, every
   updateAllTime seconds (also across the millis() wrap), retried after a
   failed publish, nothing while MQTT is not connected.
2. Static checks of the glue: publishAccess() is forced on (re)connect and
   polled unconditionally from loop() (so every change path - password set
   or removed, HTTPS start/stop, HTTP mode, new or uploaded certificate - is
   published within one pass), it reads only the four public values and
   never a secret, the HTTPS accessors read only the state and the
   fingerprint under the same condition as the settings page, the ESP8266
   stubs give 0 and "", the topics are documented and CI runs this test.
   Each check is also run on a changed copy, to show that it can fail.

Run: python3 tests/access/run_tests.py
"""

import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUT = HERE / "build"
OUT.mkdir(parents=True, exist_ok=True)
SKETCH = ROOT / "HeishaMon"

compiler = shutil.which("g++")
if not compiler:
    raise SystemExit("g++ is required")


def function(text: str, head: str) -> str:
    """the body of a function that starts in column 0 and ends with a '}' in column 0"""
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 3]


def read():
    return {
        "ino": (SKETCH / "HeishaMon.ino").read_text(),
        "https": (SKETCH / "httpsweb.cpp").read_text(),
        "httpsh": (SKETCH / "httpsweb.h").read_text(),
        "docs": (ROOT / "MQTT-Topics.md").read_text(encoding="utf-8"),
        "readme": (ROOT / "README.md").read_text(encoding="utf-8"),
        "ci": (ROOT / ".github/workflows/main.yml").read_text(),
    }


files = read()

# 1. host build of the real function
(OUT / "publish_access.inc").write_text(function(files["ino"], "void publishAccess(bool force) {"))
executable = OUT / "test_access"
subprocess.run(
    [compiler, "-std=c++17", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
     "-I" + str(HERE), str(HERE / "test_access.cpp"), "-o", str(executable)],
    check=True,
)
subprocess.run([str(executable)], check=True)

SECRETS = re.compile(r"password|passwd|hash|salt|api_?key|apikey|secret|private|\bkey\b|HTTPS_FILE|readStore|webauth\.bin|https\.pem|\.info\.(?!fingerprint)",
                     re.I)
# the only calls / identifiers publishAccess() may use
ALLOWED_CALLS = {"publishAccess", "millis", "connected", "webauth_login_on", "httpsAccessState", "httpsHttpMode", "httpsFingerprint",
                 "strcpy_P", "snprintf_P", "PSTR", "sizeof", "publish", "for", "if", "return"}


def strip_comments(text: str) -> str:
    return re.sub(r"//[^\n]*", "", text)


def glue_errors(f: dict) -> list:
    errors = []

    def need(text, pattern, what):
        if not re.search(pattern, text, re.S):
            errors.append(what)

    ino = f["ino"]
    need(ino, r"publishFlowLimit\(true\);\s*publishAccess\(true\);", "publishAccess(true) must run on MQTT (re)connect")
    need(ino, r"\n  publishFlowLimit\(false\);\n  publishAccess\(false\);\n", "publishAccess(false) must be polled unconditionally from loop()")
    try:
        loop = function(ino, "void loop() {")
        if "publishAccess(false);" not in loop:
            errors.append("publishAccess(false) must be in loop()")
        else:
            before = loop[:loop.index("publishAccess(false);")]
            if re.search(r"\breturn\b", before):
                errors.append("loop(): no return before publishAccess(false), else a change is not published")
    except ValueError:
        errors.append("loop() is missing")
    try:
        body = strip_comments(function(ino, "void publishAccess(bool force) {"))
        need(body, r'static const char names\[\]\[12\] PROGMEM = \{ "login", "https", "http_mode", "fingerprint" \};', "publishAccess(): the four topic names")
        need(body, r'PSTR\("%s/access/%s"\), heishamonSettings\.mqtt_topic_base, name\)', "publishAccess(): topic <base>/access/<name>")
        need(body, r"mqtt_client\.publish\(topic, i < 3 \? value : fingerprint, true\)", "publishAccess(): retained, fingerprint as the payload of the 4th")
        need(body, r"const int login = webauth_login_on\(\) \? 1 : 0;", "publishAccess(): login from webauth_login_on()")
        need(body, r"const int https = httpsAccessState\(\);", "publishAccess(): https from httpsAccessState()")
        need(body, r"const int httpMode = httpsHttpMode\(\);", "publishAccess(): http_mode from httpsHttpMode() (the setting is ESP32 only)")
        need(body, r"const char \*fingerprint = httpsFingerprint\(\);", "publishAccess(): fingerprint from httpsFingerprint()")
        # the signature covers all four values, so every change path is noticed by the poll
        need(body, r"const int values\[\] = \{ login, https, httpMode \};", "publishAccess(): values of login, https, http_mode")
        need(body, r"for \(int i = 0; i < 3; i\+\+\) signature = \(signature \^ \(uint8_t\)values\[i\]\) \* 16777619UL;", "publishAccess(): signature over the three values")
        need(body, r"for \(const char \*c = fingerprint; \*c; c\+\+\) signature = ", "publishAccess(): signature over the fingerprint")
        need(body, r"heishamonSettings\.updateAllTime \* 1000UL", "publishAccess(): the periodic full update")
        if SECRETS.search(body):
            errors.append("publishAccess() must not reference a secret: " + SECRETS.search(body).group(0))
        calls = set(re.findall(r"\b([A-Za-z_]\w*)\s*\(", body))
        if calls - ALLOWED_CALLS:
            errors.append("publishAccess(): calls outside the allowed set: " + ", ".join(sorted(calls - ALLOWED_CALLS)))
        if re.search(r"heishamonSettings\.(?!mqtt_topic_base\b|updateAllTime\b)\w+", body):
            errors.append("publishAccess(): only mqtt_topic_base and updateAllTime of the settings (others may be ESP32 only)")
    except ValueError:
        errors.append("publishAccess() is missing")

    https = f["https"]
    accessors = [m.start() for m in re.finditer(r"^uint8_t httpsAccessState\(void\) \{", https, re.M)]
    modes = [m.start() for m in re.finditer(r"^uint8_t httpsHttpMode\(void\) \{", https, re.M)]
    prints = [m.start() for m in re.finditer(r"^const char \*httpsFingerprint\(void\) \{", https, re.M)]
    if len(accessors) != 2 or len(modes) != 2 or len(prints) != 2:
        errors.append("httpsweb.cpp: httpsAccessState(), httpsHttpMode() and httpsFingerprint() for ESP32 and the ESP8266 stub")
    else:
        esp8266 = https.index("#else  // ESP8266: no HTTPS")
        for start in accessors + modes + prints:
            body = strip_comments(https[start:https.index("\n}\n", start) + 3])
            if SECRETS.search(body):
                errors.append("httpsweb.cpp: the access accessors must not reference a secret: " + SECRETS.search(body).group(0))
            if start > esp8266:
                if "httpsAccessState" in body:
                    need(body, r"\{\s*return 0;\s*\}", "ESP8266 httpsAccessState() must return 0")
                elif "httpsHttpMode" in body:
                    need(body, r"\{\s*return WEBAUTH_HTTP_ON;\s*\}", "ESP8266 httpsHttpMode() must return WEBAUTH_HTTP_ON (0)")
                else:
                    need(body, r'\{\s*return "";\s*\}', 'ESP8266 httpsFingerprint() must return ""')
            elif "httpsHttpMode" in body:
                need(body, r"\{\s*return webauth_http_mode\(heishamonSettings\.http_mode\);\s*\}", "httpsHttpMode(): the stored setting, normalized as webauth uses it")
            elif "httpsAccessState" in body:
                need(body, r"if \(!heishamonSettings\.https\) \{\s*return 0;\s*\}\s*return httpsRunning\(\) \? 1 : 2;", "httpsAccessState(): 0 off, 1 running, 2 on but not running")
            else:
                need(body, r'return state\.cert \? state\.info\.fingerprint : "";', "httpsFingerprint(): the fingerprint only with a loaded certificate")
    # the same condition and field as the settings page / getsettings
    try:
        sj = function(https, "void httpsSettingsJson(JsonDocument &doc) {")
        need(sj, r"if \(state\.cert\) \{.*doc\[F\(\"https_cert_fingerprint\"\)\] = state\.info\.fingerprint;", "httpsSettingsJson(): fingerprint under state.cert, as published")
    except ValueError:
        errors.append("httpsSettingsJson() is missing")
    need(f["httpsh"], r"uint8_t httpsAccessState\(void\);.*uint8_t httpsHttpMode\(void\);.*const char \*httpsFingerprint\(void\);", "httpsweb.h must declare the access accessors")

    for topic in ("access/login", "access/https", "access/http_mode", "access/fingerprint"):
        if not re.search(r"^%s \| Read-only, retained" % re.escape(topic), f["docs"], re.M):
            errors.append(f"MQTT-Topics.md must document {topic}")
    if "<base>/access/login" not in f["readme"]:
        errors.append("README.md must mention the access topics")
    if "python3 tests/access/run_tests.py" not in f["ci"]:
        errors.append("the CI workflow must run tests/access/run_tests.py")
    return errors


errors = glue_errors(files)
if errors:
    raise SystemExit("glue checks failed:\n  " + "\n  ".join(errors))

MUTATIONS = [
    ("ino", "      publishAccess(true);\n", ""),
    ("ino", "  publishAccess(false);\n", ""),
    ("ino", "  publishFlowLimit(false);\n  publishAccess(false);\n", "  publishFlowLimit(false);\n  if (heishamonSettings.https) publishAccess(false);\n"),
    ("ino", '"login", "https", "http_mode", "fingerprint"', '"login", "https", "httpmode", "fingerprint"'),
    ("ino", 'PSTR("%s/access/%s")', 'PSTR("%s/web/%s")'),
    ("ino", "mqtt_client.publish(topic, i < 3 ? value : fingerprint, true)", "mqtt_client.publish(topic, i < 3 ? value : fingerprint, false)"),
    ("ino", "for (int i = 0; i < 3; i++) signature", "for (int i = 0; i < 2; i++) signature"),
    ("ino", "  for (const char *c = fingerprint; *c; c++) signature = (signature ^ (uint8_t)*c) * 16777619UL;\n", ""),
    ("ino", "const char *fingerprint = httpsFingerprint();", "const char *fingerprint = heishamonSettings.mqtt_password;"),
    ("ino", "const int login = webauth_login_on() ? 1 : 0;", "const int login = webauth_api_key_set() ? 1 : 0;"),
    ("https", 'return state.cert ? state.info.fingerprint : "";', 'return state.cert ? state.info.subject : "";'),
    ("https", "  return httpsRunning() ? 1 : 2;", "  return httpsRunning() ? 1 : 0;"),
    ("https", "  return WEBAUTH_HTTP_ON;  // no HTTPS", "  return heishamonSettings.http_mode;  // no HTTPS"),
    ("ino", "const int httpMode = httpsHttpMode();", "const int httpMode = heishamonSettings.http_mode;"),
    ("https", 'const char *httpsFingerprint(void) {\n  return "";', 'const char *httpsFingerprint(void) {\n  return "00";'),
    ("docs", "access/http_mode | Read-only", "access/httpmode | Read-only"),
    ("readme", "<base>/access/login", "<base>/access/x"),
    ("ci", "python3 tests/access/run_tests.py", "true"),
]
for name, old, new in MUTATIONS:
    if old not in files[name]:
        raise SystemExit(f"mutation not applicable to {name}: {old!r}")
    changed = dict(files)
    changed[name] = files[name].replace(old, new, 1)
    if not glue_errors(changed):
        raise SystemExit(f"glue check did not notice: {name}: {old!r} -> {new!r}")

print(f"PASS: access topics glue ({len(MUTATIONS)} mutations caught)")
