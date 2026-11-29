"""Host test of the interface to the Home Assistant integration (step F2).

1. Builds test_f2.cpp with the real HeishaMon/src/common/haif.cpp and the
   glue cut out of HeishaMon/HeishaMon.ino (publishInfo(), publishFailsafe(),
   failsafeLoop(), mqttBundle(), runCommand()) against ArduinoJson (the
   single header of the release, checked by SHA-256 and downloaded once into
   tests/f2/build/) and small stubs, with -DESP8266 and with -DESP32, and runs
   it: the command bundle (malformed JSON, oversize, too many commands, ids,
   unknown commands, mixed valid / invalid entries, value types, the exact
   result JSON and its worst case size against the MQTT buffer), the self
   report (exact JSON, no secrets, model once known), the failsafe state
   machine (never armed never fires, fires once, re-arm, millis() wrap, time
   without MQTT counts, disabled) and the command list (syntax and check).
2. Static checks of the glue that cannot run on the host: the MQTT topics and
   their dispatch, the same command path as <base>/commands/<name>, the
   (re)connect, loop(), the settings (stored, loaded, checked when saved, on the
   settings page), the documentation and CI. Each check is also run on a changed
   copy, to show that it can fail.

The command result codes of the real command tables (command_run(),
command_check()) are tested by Tools/test_commands.py.

Run: python3 tests/f2/run_tests.py
Offline: put ArduinoJson-v7.4.2.h into tests/f2/build/ first.
"""

import hashlib
import re
import shutil
import subprocess
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUT = HERE / "build"
OUT.mkdir(parents=True, exist_ok=True)
SKETCH = ROOT / "HeishaMon"
COMMON = SKETCH / "src" / "common"

ARDUINOJSON_VERSION = "7.4.2"
ARDUINOJSON_SHA256 = "a05ac98f4481d2398c103ca5ffcce8e2fcd7fa2fa1d8d9f38d5757454f448d97"
ARDUINOJSON_URL = f"https://github.com/bblanchon/ArduinoJson/releases/download/v{ARDUINOJSON_VERSION}/ArduinoJson-v{ARDUINOJSON_VERSION}.h"

compiler = shutil.which("g++")
if not compiler:
    raise SystemExit("g++ is required")


def arduinojson() -> Path:
    header = OUT / f"ArduinoJson-v{ARDUINOJSON_VERSION}.h"
    if not header.exists():
        print(f"downloading {ARDUINOJSON_URL}")
        with urllib.request.urlopen(ARDUINOJSON_URL, timeout=60) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != ARDUINOJSON_SHA256:
            raise SystemExit("ArduinoJson header: SHA-256 mismatch")
        header.write_bytes(data)
    elif hashlib.sha256(header.read_bytes()).hexdigest() != ARDUINOJSON_SHA256:
        raise SystemExit(f"{header}: SHA-256 mismatch, delete it to download it again")
    include = OUT / "include"
    include.mkdir(exist_ok=True)
    (include / "ArduinoJson.h").write_text(f'#pragma GCC system_header\n#include "../ArduinoJson-v{ARDUINOJSON_VERSION}.h"\n')
    return include


def function(text: str, head: str) -> str:
    """the body of a function that starts in column 0 and ends with a '}' in column 0"""
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 3]


def read():
    return {
        "ino": (SKETCH / "HeishaMon.ino").read_text(),
        "commands": (SKETCH / "commands.cpp").read_text(),
        "wf": (SKETCH / "webfunctions.cpp").read_text(),
        "wfh": (SKETCH / "webfunctions.h").read_text(),
        "html": (SKETCH / "htmlcode.h").read_text(encoding="utf-8"),
        "haif": (COMMON / "haif.cpp").read_text(),
        "docs": (ROOT / "MQTT-Topics.md").read_text(encoding="utf-8"),
        "readme": (ROOT / "README.md").read_text(encoding="utf-8"),
        "ci": (ROOT / ".github/workflows/main.yml").read_text(),
        "agents": (ROOT / "AGENTS.md").read_text(encoding="utf-8"),
    }


files = read()

# 1. host build: the pure module and the real glue
GLUE_START = "// What this build has, for <base>/info"
GLUE_END = "// A received data block: remember its values for the flow limit"
ino = files["ino"]
(OUT / "glue.inc").write_text(ino[ino.index(GLUE_START):ino.index(GLUE_END)])
include = arduinojson()
for board in ("ESP8266", "ESP32"):
    executable = OUT / f"test_f2_{board.lower()}"
    subprocess.run(
        [compiler, "-std=c++17", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
         # a false positive of GCC inside ArduinoJson's iterators, with the sanitizers
         "-Wno-maybe-uninitialized",
         "-D" + board, "-isystem", str(include), "-I" + str(COMMON), "-I" + str(HERE), str(HERE / "test_f2.cpp"), str(COMMON / "haif.cpp"),
         "-o", str(executable)],
        check=True,
    )
    subprocess.run([str(executable)], check=True)

# the settings form through the real webserver: long values in pieces, joined by the real cacheSettings()
wf = files["wf"]
(OUT / "cache.inc").write_text(function(wf, "int cacheSettings(struct webserver_t *client, struct arguments_t * args) {"))
(OUT / "settings_value_max.inc").write_text(re.search(r"^#define SETTINGS_VALUE_MAX \d+", files["wfh"], re.M).group(0) + "\n")
WEBSERVER_TESTS = ROOT / "tests" / "webserver"
for size in (128, 512):  # WEBSERVER_BUFFER_SIZE of the ESP8266 and of the ESP32
    executable = OUT / f"test_cache_{size}"
    subprocess.run(
        [compiler, "-std=c++17", "-g", "-O1", "-Wall", "-Wno-write-strings", "-Wno-unused-function", "-Wno-register",
         "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", f"-DWEBSERVER_BUFFER_SIZE={size}",
         "-I" + str(WEBSERVER_TESTS / "stubs"), "-I" + str(COMMON), "-I" + str(HERE), str(HERE / "test_cache.cpp")]
        + [str(COMMON / n) for n in ("webserver.cpp", "strnstr.cpp", "strncasestr.cpp", "base64.cpp", "sha1.cpp", "haif.cpp")]
        + ["-isystem", str(include), "-Wno-maybe-uninitialized", "-o", str(executable)],
        check=True,
    )
    subprocess.run([str(executable)], check=True)

SECRETS = re.compile(r"password|passwd|apikey|api_key|secret|hash|wifi_ssid|mqtt_username|mqtt_server", re.I)


def strip_comments(text: str) -> str:
    return re.sub(r"//[^\n]*", "", text)


def glue_errors(f: dict) -> list:
    errors = []

    def need(text, pattern, what):
        if not re.search(pattern, text, re.S):
            errors.append(what)

    ino = f["ino"]
    # the callback: bundle and heartbeat before the generic commands/ branch, the own result ignored
    try:
        cb = function(ino, "void mqtt_callback(char* topic, byte* payload, unsigned int length) {")
        bundle = cb.find('strcmp_P(topic_command, PSTR("commands/bundle")) == 0')
        result = cb.find('strcmp_P(topic_command, PSTR("commands/result")) == 0')
        heartbeat = cb.find('strcmp_P(topic_command, PSTR("failsafe/heartbeat")) == 0')
        generic = cb.find("strncmp(topic_command, mqtt_topic_commands, strlen(mqtt_topic_commands)) == 0")
        if min(bundle, result, heartbeat, generic) < 0 or not (bundle < generic and result < generic and heartbeat < generic):
            errors.append("mqtt_callback(): commands/bundle, commands/result and failsafe/heartbeat must be handled before the commands/ prefix")
        need(cb, r'PSTR\("commands/bundle"\)\) == 0\) \{[^\n]*\n\s*mqttBundle\(msg, length\);', "mqtt_callback(): commands/bundle -> mqttBundle(msg, length)")
        need(cb, r'PSTR\("commands/result"\)\) == 0\) \{\s*//[^\n]*\n\s*\} else if', "mqtt_callback(): the own commands/result is ignored")
        need(cb, r'PSTR\("failsafe/heartbeat"\)\) == 0\) \{\s*failsafe_heartbeat\(&failsafe, millis\(\)\);', "mqtt_callback(): a heartbeat (any payload) arms the failsafe")
        if re.search(r'PSTR\("failsafe/heartbeat"\)\) == 0\) \{[^}]*\bif\b', cb):
            errors.append("mqtt_callback(): every heartbeat counts, whatever the payload")
    except ValueError:
        errors.append("mqtt_callback() is missing")
    # the same command path as <base>/commands/<name>
    need(f["commands"], r"void send_heatpump_command\(char\* topic, char \*msg, bool \(\*send_command\)\(byte\*, int\), void \(\*log_message\)\(char\*\), bool optionalPCB\) \{\s*command_run\(topic, msg, send_command, log_message, optionalPCB\);\s*\}",
         "send_heatpump_command() must be command_run(), so the bundle and the failsafe use the same path")
    need(ino, r"static uint8_t runCommand\(const char \*name, char \*value, void \*ctx\) \{\s*\(void\)ctx;\s*return command_run\(name, value, send_command, log_message, heishamonSettings\.optionalPCB\);",
         "runCommand(): command_run() with send_command (flow limit, listen only, buffer) and the optional PCB setting")
    need(ino, r"haif_bundle\(payload, length, runCommand, NULL,", "mqttBundle(): haif_bundle() with runCommand")
    need(ino, r'PSTR\("%s/commands/result"\), heishamonSettings\.mqtt_topic_base\);\s*if \(!mqtt_client\.publish\(topic, buffer, false\)\)', "mqttBundle(): the result, not retained, a failed publish logged")
    need(ino, r"failsafe_list_parse\(heishamonSettings\.failsafeCommands, applyFailsafeEntry, NULL,", "failsafeLoop(): the list through applyFailsafeEntry")
    need(ino, r"static bool applyFailsafeEntry\(const char \*name, char \*value, void \*ctx\) \{\s*const uint8_t result = runCommand\(name, value, ctx\);", "applyFailsafeEntry(): runCommand()")
    need(ino, r'PSTR\("%s/failsafe/state"\)', "publishFailsafe(): <base>/failsafe/state")
    need(ino, r"reported = mqtt_client\.publish\(topic, value, true\) \? state : -1;", "publishFailsafe(): retained, retried")
    need(ino, r'PSTR\("%s/info"\)', "publishInfo(): <base>/info")
    need(ino, r"mqtt_client\.publish\(topic, info, true\)", "publishInfo(): retained")
    need(ino, r"failsafe_update\(&failsafe, heishamonSettings\.failsafe, heishamonSettings\.failsafeTimeout, millis\(\)\); // 0 or 3", "setup(): the failsafe state from the settings")
    # the self report reads no setting but the topic base
    try:
        info = strip_comments(function(ino, "void publishInfo(bool force) {"))
        if SECRETS.search(info):
            errors.append("publishInfo() must not reference a secret: " + SECRETS.search(info).group(0))
        if re.search(r"heishamonSettings\.(?!mqtt_topic_base\b)\w+", info):
            errors.append("publishInfo(): only mqtt_topic_base of the settings")
        need(info, r"haif_info\(info, sizeof\(info\), heishamon_version, boardName, model, capabilities\)", "publishInfo(): version, board, model, capabilities only")
    except ValueError:
        errors.append("publishInfo() is missing")
    try:
        caps = ino[ino.index("static const char infoCapabilities[] PROGMEM"):ino.index("void publishInfo(bool force) {")]
        need(caps, r'"flowlimit,access,bundle,failsafe,optional_pcb,opentherm,rules,1wire,s0"\s*#ifdef ESP32\s*",https,mqtt_tls,modbus,proxy,ethernet"\s*#endif',
             "infoCapabilities: the ESP32 only features only on ESP32")
    except ValueError:
        errors.append("infoCapabilities is missing")
    need(f["haif"], r'doc\["version"\] = version;\s*doc\["board"\] = board;', "haif_info(): version and board")
    # (re)connect
    need(ino, r"publishFlowLimit\(true\);\s*publishAccess\(true\);\s*publishInfo\(true\);\s*publishFailsafe\(true\);", "publishInfo(true) and publishFailsafe(true) on MQTT (re)connect")
    need(ino, r'sprintf_P\(topic, PSTR\("%s/failsafe/heartbeat"\), heishamonSettings\.mqtt_topic_base\);\s*mqtt_client\.publish\(topic, "", true\);\s*mqtt_client\.subscribe\(topic\);',
         "reconnect: remove a retained heartbeat, then subscribe <base>/failsafe/heartbeat")
    need(ino, r'sprintf\(topic, "%s/%s/#", heishamonSettings\.mqtt_topic_base, mqtt_topic_commands\);\s*mqtt_client\.subscribe\(topic\);', "reconnect: commands/# (delivers commands/bundle)")
    # loop(): polled unconditionally, also without MQTT
    try:
        loop = function(ino, "void loop() {")
        need(loop, r"\n  publishAccess\(false\);\n  failsafeLoop\(\);[^\n]*\n  publishInfo\(false\);\n", "loop(): failsafeLoop() and publishInfo(false) unconditionally after publishAccess(false)")
        if "failsafeLoop();" in loop and re.search(r"\breturn\b", loop[:loop.index("failsafeLoop();")]):
            errors.append("loop(): no return before failsafeLoop()")
    except ValueError:
        errors.append("loop() is missing")
    try:
        fl = strip_comments(function(ino, "void failsafeLoop() {"))
        if "connected" in fl:
            errors.append("failsafeLoop(): must not depend on the MQTT connection (that time counts)")
    except ValueError:
        errors.append("failsafeLoop() is missing")

    # settings
    wfh = f["wfh"]
    need(wfh, r"bool failsafe = false;\s*uint16_t failsafeTimeout = FAILSAFE_TIMEOUT_DEFAULT;\s*char failsafeCommands\[FAILSAFE_LIST_LEN\] = \"\";", "settingsStruct: failsafe off, 15 minutes, no commands")
    wf = f["wf"]
    need(wf, r'heishamonSettings->failsafe = \( jsonDoc\[F\("failsafe"\)\] == "enabled" \) \? true : false;', "loadSettings(): failsafe")
    need(wf, r'heishamonSettings->failsafeTimeout = failsafe_timeout\(timeoutValue\.isNull\(\) \? 0 : timeoutValue\.as<long>\(\)\);', "loadSettings(): the timeout, clamped")
    need(wf, r'strlcpy\(heishamonSettings->failsafeCommands, jsonDoc\[F\("failsafe_commands"\)\] \| "", sizeof\(heishamonSettings->failsafeCommands\)\);', "loadSettings(): the command list")
    need(wf, r'jsonDoc\[F\("failsafe"\)\] = heishamonSettings->failsafe \? "enabled" : "disabled";\s*jsonDoc\[F\("failsafe_timeout"\)\] = heishamonSettings->failsafeTimeout;\s*jsonDoc\[F\("failsafe_commands"\)\] = heishamonSettings->failsafeCommands;',
         "settingsToJson(): the three failsafe settings")
    need(wf, r'jsonDoc\[F\("failsafe"\)\] = String\("disabled"\);', "saveSettings(): an unticked failsafe box is off")
    need(wf, r'"failsafe_timeout"\) == 0\) \{\s*jsonDoc\[F\("failsafe_timeout"\)\] = failsafe_timeout\(atol\(tmp->value\.c_str\(\)\)\);', "saveSettings(): the timeout, clamped")
    need(wf, r'"failsafe_commands"\) == 0\) \{\s*failsafe_commands = tmp->value\.c_str\(\);', "saveSettings(): the posted command list is kept for the check after the loop")
    need(wf, r'bool optionalPCB = jsonDoc\[F\("optionalPCB"\)\] == "enabled";\s*char err\[128\];\s*if \(failsafe_list_valid\(failsafe_commands, checkFailsafeEntry, &optionalPCB, err, sizeof\(err\)\)\) \{\s*jsonDoc\[F\("failsafe_commands"\)\] = failsafe_commands;\s*\} else \{\s*failsafeListRejected = true;',
         "saveSettings(): the command list checked against the command tables with the optional PCB setting of the form, a refused list is not stored")
    need(wf, r"return command_check\(name, value, \*\(const bool \*\)ctx\);", "checkFailsafeEntry(): command_check() with the optional PCB setting")
    need(wf, r'loadSettings\(heishamonSettings\); //load config file to current settings\s*failsafe_restart\(&failsafe, millis\(\)\);', "saveSettings(): the timeout starts again on a save")
    for where, pattern in (("wf", r'PSTR\("Failsafe command list not saved, the previous one is kept: %s"\), err\);\s*haif_log_safe\(msg\);'),
                           ("ino", r'PSTR\("Failsafe: %s=%s %s"\), name, value, reason\);\s*haif_log_safe\(msg\);'),
                           ("ino", r'if \(count < 0\) \{\s*haif_log_safe\(msg\);')):
        need(f[where], pattern, "log lines that echo outside text go through haif_log_safe(): " + pattern[:40])
    # long form values come in pieces: cacheSettings() joins them (tested with the real webserver below)
    try:
        cache = function(wf, "int cacheSettings(struct webserver_t *client, struct arguments_t * args) {")
        need(cache, r"const bool more = head != NULL && args->value != NULL && strcmp\(head->name\.c_str\(\), \(char \*\)args->name\) == 0;", "cacheSettings(): a piece of the same field is joined")
    except ValueError:
        errors.append("cacheSettings() is missing")
    need(ino, r'const uint8_t message = settingsSaveMessage\(\);.*?PSTR\("Location: /settings\?m=%u#system"\)', "the redirect after saving shows the refused list")
    need(wf, r"message == SETTINGS_MSG_FAILSAFE_LIST \? PSTR\(", "the settings page has a message for a refused list")
    need(wf, r"bool wrongPassword = false;\s*failsafeListRejected = false;", "saveSettings(): the refused-list flag is reset at the start of each save")
    html = f["html"]
    need(html, r"<input type='checkbox' name='failsafe' value='enabled'>", "settings page: failsafe checkbox")
    need(html, r"<input type='number' name='failsafe_timeout' class='setting-input' min='2' max='1440'", "settings page: timeout 2..1440")
    need(html, r"<input type='text' name='failsafe_commands' maxlength='191'", "settings page: command list (FAILSAFE_LIST_LEN - 1)")

    # documentation and CI
    docs = f["docs"]
    for topic in ("info", "commands/bundle", "commands/result", "failsafe/heartbeat", "failsafe/state"):
        if not re.search(r"^%s \|" % re.escape(topic), docs, re.M):
            errors.append(f"MQTT-Topics.md must document {topic}")
    for reason in ("unknown_command", "invalid_value", "installer_locked", "optional_pcb_off", "not_sent", "oversize", "too_many_commands", "invalid_json", "invalid_id", "no_commands"):
        if reason not in docs:
            errors.append(f"MQTT-Topics.md must explain {reason}")
    for key in ("failsafe/heartbeat", "Failsafe", "commands/bundle"):
        if key not in f["readme"]:
            errors.append(f"README.md must mention {key}")
    if "python3 tests/f2/run_tests.py" not in f["ci"]:
        errors.append("the CI workflow must run tests/f2/run_tests.py")
    if "python3 tests/f2/run_tests.py" not in f["agents"]:
        errors.append("AGENTS.md must mention tests/f2/run_tests.py")
    return errors


errors = glue_errors(files)
if errors:
    raise SystemExit("glue checks failed:\n  " + "\n  ".join(errors))

MUTATIONS = [
    ("ino", '      mqttBundle(msg, length);\n', ''),
    ("ino", '      failsafe_heartbeat(&failsafe, millis()); //', '      if (length > 1) failsafe_heartbeat(&failsafe, millis()); //'),
    ("wf", '  failsafeListRejected = false; // only this save counts', '  // only this save counts'),
    ("ino", 'return command_run(name, value, send_command, log_message, heishamonSettings.optionalPCB);', 'return command_run(name, value, send_command, log_message, false);'),
    ("commands", "  command_run(topic, msg, send_command, log_message, optionalPCB);\n}", "  (void)topic;\n}"),
    ("ino", "if (!mqtt_client.publish(topic, buffer, false))", "if (!mqtt_client.publish(topic, buffer, true))"),
    ("ino", "      publishFailsafe(true);\n", ""),
    ("ino", "      publishInfo(true);\n", ""),
    ("ino", '      mqtt_client.publish(topic, "", true);\n      mqtt_client.subscribe(topic);\n', '      mqtt_client.subscribe(topic);\n'),
    ("ino", "  failsafeLoop(); //", "  if (mqtt_client.connected()) failsafeLoop(); //"),
    ("ino", "char boardName[8];", "char boardName[8]; (void)heishamonSettings.mqtt_password;"),
    ("ino", '",https,mqtt_tls,modbus,proxy,ethernet"\n#endif', '#endif\n",https,mqtt_tls,modbus,proxy,ethernet"'),
    ("ino", 'reported = mqtt_client.publish(topic, value, true) ? state : -1;', 'reported = mqtt_client.publish(topic, value, false) ? state : -1;'),
    ("wf", 'if (failsafe_list_valid(failsafe_commands, checkFailsafeEntry, &optionalPCB, err, sizeof(err))) {', 'if (true) {'),
    ("wf", 'bool optionalPCB = jsonDoc[F("optionalPCB")] == "enabled";', 'bool optionalPCB = true;'),
    ("wf", '  failsafe_restart(&failsafe, millis());', '  (void)failsafe;'),
    ("wf", '      haif_log_safe(msg); // echoes the input\n', ''),
    ("ino", '  haif_log_safe(msg); // the value is outside text', '  // the value is outside text'),
    ("wf", 'strcmp(head->name.c_str(), (char *)args->name) == 0;', 'false;'),
    ("wf", '  jsonDoc[F("failsafe")] = String("disabled");\n', ''),
    ("wfh", "bool failsafe = false;", "bool failsafe = true;"),
    ("html", "name='failsafe_timeout' class='setting-input' min='2' max='1440'", "name='failsafe_timeout' class='setting-input' min='1' max='1440'"),
    ("docs", "failsafe/state |", "failsafe/status |"),
    ("ci", "python3 tests/f2/run_tests.py", "true"),
]
for name, old, new in MUTATIONS:
    if old not in files[name]:
        raise SystemExit(f"mutation not applicable to {name}: {old!r}")
    changed = dict(files)
    changed[name] = files[name].replace(old, new, 1)
    if not glue_errors(changed):
        raise SystemExit(f"glue check did not notice: {name}: {old!r} -> {new!r}")

print(f"PASS: Home Assistant interface glue ({len(MUTATIONS)} mutations caught)")
