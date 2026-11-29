// Host test of the interface to the Home Assistant integration: the real src/common/haif.cpp (command bundle,
// self report, failsafe, command list) and the glue of HeishaMon.ino (publishInfo(), publishFailsafe(),
// failsafeLoop(), mqttBundle(), cut out of the sketch by run_tests.py into build/glue.inc) against small stubs.
// Built twice by run_tests.py: with -DESP8266 and with -DESP32.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "haif.h"

static int failures = 0;
#define CHECK(c)                                                            \
  do {                                                                      \
    if (!(c)) {                                                             \
      fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
      failures++;                                                           \
    }                                                                       \
  } while (0)
#define CHECK_EQ(a, b)                                                                                          \
  do {                                                                                                          \
    std::string _a = (a), _b = (b);                                                                             \
    if (_a != _b) {                                                                                             \
      fprintf(stderr, "%s:%d: CHECK_EQ failed:\n  got      %s\n  expected %s\n", __FILE__, __LINE__, _a.c_str(), _b.c_str()); \
      failures++;                                                                                               \
    }                                                                                                           \
  } while (0)

// ---------------------------------------------------------------------------------------------------------------
// stubs for the glue
#define PROGMEM
#define PSTR(s) (s)
#define snprintf_P snprintf
#define sprintf_P sprintf
#define strcpy_P strcpy
#define _F(a) ((char *)(a))
typedef unsigned char byte;

struct Published {
  std::string topic, payload;
  bool retain;
};
static std::vector<Published> sent;
static bool connectedNow = true;
static bool publishOk = true;
struct MqttStub {
  bool connected() { return connectedNow; }
  bool publish(const char *topic, const char *payload, bool retain) {
    if (!connectedNow) return false;
    sent.push_back({ topic, payload, retain });
    return publishOk;
  }
} mqtt_client;

struct {
  char mqtt_topic_base[128] = "panasonic_heat_pump";
  unsigned int updateAllTime = 300;
  bool optionalPCB = false;
  bool failsafe = false;
  uint16_t failsafeTimeout = 15;
  char failsafeCommands[FAILSAFE_LIST_LEN] = "";
  // never read by the glue: here so that a test can see that no secret reaches <base>/info
  char mqtt_password[65] = "SECRET-mqtt";
  char wifi_password[65] = "SECRET-wifi";
  char ota_password[40] = "SECRET-ota";
} heishamonSettings;

static uint32_t nowMs = 1000;
unsigned long millis() { return nowMs; }
char actData[203] = { 0 };
static const char *heishamon_version = "4.4.1-st03psn.2";
static std::vector<std::string> logs;
void log_message(char *msg) { logs.push_back(msg); }
bool send_command(byte *, int) { return true; }

// command_run() stub: records the calls, the result per name from a small table
struct Run {
  std::string name, value;
  bool optionalPCB;
};
static std::vector<Run> runs;
static uint8_t resultFor(const std::string &name) {
  if (name == "SetQuietMode" || name == "SetQuietModePriority" || name == "SetZ1HeatRequestTemperature" || name == "SetCurves") return HAIF_CMD_ACCEPTED;
  if (name == "SetSterilizationTemp") return HAIF_CMD_INVALID_VALUE;
  if (name == "SetAntiFreezeMode") return HAIF_CMD_INSTALLER_LOCKED;
  if (name == "SetSmartGridMode") return HAIF_CMD_OPTIONAL_PCB_OFF;
  if (name == "SetHeatpump") return HAIF_CMD_NOT_SENT;
  return HAIF_CMD_UNKNOWN;
}
uint8_t command_run(const char *name, char *msg, bool (*)(byte *, int), void (*)(char *), bool optionalPCB) {
  runs.push_back({ name, msg, optionalPCB });
  return resultFor(name);
}

#include "build/glue.inc"

// ---------------------------------------------------------------------------------------------------------------
// the pure module

static std::vector<Run> pureRuns;
static uint8_t pureRun(const char *name, char *value, void *ctx) {
  CHECK(ctx == (void *)&pureRuns);
  CHECK(strlen(value) <= HAIF_VALUE_MAX);
  pureRuns.push_back({ name, value, false });
  return resultFor(name);
}

static std::string bundle(const std::string &payload) {
  pureRuns.clear();
  char out[HAIF_RESULT_MAX + 1];
  memset(out, 'x', sizeof(out));
  size_t length = haif_bundle(payload.data(), payload.size(), pureRun, &pureRuns, out, sizeof(out));
  CHECK(length > 0 && length <= HAIF_RESULT_MAX && strlen(out) == length);
  return std::string(out, length);
}

static void testBundle() {
  // the example of the documentation
  CHECK_EQ(bundle(R"({"id":"ha-1","commands":{"SetQuietMode":"1","SetQuietModePriority":"1"}})"),
           R"({"id":"ha-1","accepted":["SetQuietMode","SetQuietModePriority"],"rejected":[]})");
  CHECK(pureRuns.size() == 2 && pureRuns[0].name == "SetQuietMode" && pureRuns[0].value == "1" && pureRuns[1].name == "SetQuietModePriority");

  // mixed: unknown and refused entries do not stop the others, the order is kept, each reason
  CHECK_EQ(bundle(R"({"id":"m","commands":{"SetNoSuch":"1","SetQuietMode":"2","SetSterilizationTemp":"54","SetAntiFreezeMode":"1",)"
                  R"("SetSmartGridMode":"1","SetHeatpump":"1","SetZ1HeatRequestTemperature":"-2"}})"),
           R"({"id":"m","accepted":["SetQuietMode","SetZ1HeatRequestTemperature"],"rejected":[{"name":"SetNoSuch","reason":"unknown_command"},)"
           R"({"name":"SetSterilizationTemp","reason":"invalid_value"},{"name":"SetAntiFreezeMode","reason":"installer_locked"},)"
           R"({"name":"SetSmartGridMode","reason":"optional_pcb_off"},{"name":"SetHeatpump","reason":"not_sent"}]})");
  CHECK(pureRuns.size() == 7);
  if (pureRuns.size() == 7) {
    const char *order[] = { "SetNoSuch", "SetQuietMode", "SetSterilizationTemp", "SetAntiFreezeMode", "SetSmartGridMode", "SetHeatpump", "SetZ1HeatRequestTemperature" };
    for (int i = 0; i < 7; i++) CHECK(pureRuns[i].name == order[i]);
    CHECK(pureRuns[6].value == "-2");
  }

  // value types: numbers and objects as JSON text, true / false as 1 / 0, null refused without running it
  CHECK_EQ(bundle(R"({"id":"t","commands":{"SetQuietMode":3,"SetZ1HeatRequestTemperature":-1.5,"SetQuietModePriority":true,)"
                  R"("SetCurves":{"zone1":{"heat":{"target":{"high":35}}}},"SetSterilizationTemp":null}})"),
           R"({"id":"t","accepted":["SetQuietMode","SetZ1HeatRequestTemperature","SetQuietModePriority","SetCurves"],)"
           R"("rejected":[{"name":"SetSterilizationTemp","reason":"invalid_value"}]})");
  CHECK(pureRuns.size() == 4);
  if (pureRuns.size() == 4) {
    CHECK(pureRuns[0].value == "3");
    CHECK(pureRuns[1].value == "-1.5");
    CHECK(pureRuns[2].value == "1");
    CHECK(pureRuns[3].value == R"({"zone1":{"heat":{"target":{"high":35}}}})");
  }
  bundle(R"({"id":"f","commands":{"SetQuietModePriority":false}})");
  CHECK(pureRuns.size() == 1 && pureRuns[0].value == "0");

  // a value longer than HAIF_VALUE_MAX is refused, not cut
  std::string longValue(HAIF_VALUE_MAX + 1, '1');
  CHECK_EQ(bundle(R"({"id":"l","commands":{"SetQuietMode":")" + longValue + R"("}})"), R"({"id":"l","accepted":[],"rejected":[{"name":"SetQuietMode","reason":"invalid_value"}]})");
  CHECK(pureRuns.empty());
  std::string maxValue(HAIF_VALUE_MAX, '1');
  bundle(R"({"id":"l","commands":{"SetQuietMode":")" + maxValue + R"("}})");
  CHECK(pureRuns.size() == 1 && pureRuns[0].value == maxValue);

  // duplicate keys: ArduinoJson 7 keeps the last value only (observed), so the command runs once
  CHECK_EQ(bundle(R"({"id":"d","commands":{"SetQuietMode":"1","SetQuietMode":"2"}})"), R"({"id":"d","accepted":["SetQuietMode"],"rejected":[]})");
  CHECK(pureRuns.size() == 1 && pureRuns[0].value == "2");

  // names are echoed with letters, digits and '_' only, at most HAIF_NAME_ECHO_MAX characters
  CHECK_EQ(bundle(R"({"id":"n","commands":{"Set\"Quiet\\Mode<script>":"1","SetAVeryLongCommandNameThatIsNotThere":"1"}})"),
           R"({"id":"n","accepted":[],"rejected":[{"name":"Set?Quiet?Mode?script?","reason":"unknown_command"},)"
           R"({"name":"SetAVeryLongCommandNameThatI","reason":"unknown_command"}]})");
  CHECK(pureRuns.size() == 2 && pureRuns[0].name == "Set\"Quiet\\Mode<script>");

  // errors of the whole bundle: nothing runs
  CHECK_EQ(bundle("{\"id\":\"x\",\"commands\":{\"SetQuietMode\":\"1\""), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_json"})");
  CHECK(pureRuns.empty());
  CHECK_EQ(bundle(""), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_json"})");
  CHECK_EQ(bundle("SetQuietMode=1"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_json"})");
  CHECK_EQ(bundle("[1,2]"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_json"})");
  CHECK_EQ(bundle("\"text\""), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_json"})");
  CHECK_EQ(bundle(R"({"id":"x","commands":{"SetCurves":{"a":{"b":{"c":{"d":{"e":1}}}}}}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_json"})");
  CHECK(pureRuns.empty());
  CHECK_EQ(bundle(R"({"commands":{"SetQuietMode":"1"}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_id"})");
  CHECK_EQ(bundle(R"({"id":12,"commands":{"SetQuietMode":"1"}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_id"})");
  CHECK_EQ(bundle(R"({"id":"","commands":{"SetQuietMode":"1"}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_id"})");
  CHECK_EQ(bundle(R"({"id":"a\"b","commands":{"SetQuietMode":"1"}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_id"})");
  CHECK_EQ(bundle(R"({"id":"a\nb","commands":{"SetQuietMode":"1"}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_id"})");
  CHECK_EQ(bundle(R"({"id":"123456789012345678901234567890123","commands":{"SetQuietMode":"1"}})"), R"({"id":null,"accepted":[],"rejected":[],"error":"invalid_id"})");
  CHECK(pureRuns.empty());
  CHECK_EQ(bundle(R"({"id":"12345678901234567890123456789012","commands":{"SetQuietMode":"1"}})"),
           R"({"id":"12345678901234567890123456789012","accepted":["SetQuietMode"],"rejected":[]})");
  CHECK_EQ(bundle(R"({"id":"e"})"), R"({"id":"e","accepted":[],"rejected":[],"error":"no_commands"})");
  CHECK_EQ(bundle(R"({"id":"e","commands":{}})"), R"({"id":"e","accepted":[],"rejected":[],"error":"no_commands"})");
  CHECK_EQ(bundle(R"({"id":"e","commands":["SetQuietMode"]})"), R"({"id":"e","accepted":[],"rejected":[],"error":"no_commands"})");
  CHECK(pureRuns.empty());

  // at most HAIF_BUNDLE_MAX_COMMANDS
  std::string ten = R"({"id":"c","commands":{)", eleven;
  for (int i = 0; i < HAIF_BUNDLE_MAX_COMMANDS; i++) ten += (i ? "," : "") + std::string("\"SetX") + std::to_string(i) + "\":\"1\"";
  eleven = ten + ",\"SetX10\":\"1\"}}";
  ten += "}}";
  bundle(ten);
  CHECK(pureRuns.size() == HAIF_BUNDLE_MAX_COMMANDS);
  CHECK_EQ(bundle(eleven), R"({"id":"c","accepted":[],"rejected":[],"error":"too_many_commands"})");
  CHECK(pureRuns.empty());

  // at most HAIF_BUNDLE_MAX_PAYLOAD bytes
  std::string payload = R"({"id":"o","commands":{"SetQuietMode":"1"}})";
  std::string padded = payload.substr(0, payload.size() - 1) + std::string(HAIF_BUNDLE_MAX_PAYLOAD - payload.size(), ' ') + "}";
  CHECK(padded.size() == HAIF_BUNDLE_MAX_PAYLOAD);
  CHECK_EQ(bundle(padded), R"({"id":"o","accepted":["SetQuietMode"],"rejected":[]})");
  CHECK_EQ(bundle(padded + " "), R"({"id":null,"accepted":[],"rejected":[],"error":"oversize"})");
  CHECK(pureRuns.empty());
  // the length counts, not a NUL: a payload is not NUL terminated
  std::string withTail = payload + "garbage";
  pureRuns.clear();
  char out[HAIF_RESULT_MAX + 1];
  size_t n = haif_bundle(withTail.data(), payload.size(), pureRun, &pureRuns, out, sizeof(out));
  CHECK(n > 0 && std::string(out, n) == R"({"id":"o","accepted":["SetQuietMode"],"rejected":[]})");
  // too small an output buffer: refused
  CHECK(haif_bundle(payload.data(), payload.size(), pureRun, &pureRuns, out, HAIF_RESULT_MAX) == 0);

  // the worst case result fits HAIF_RESULT_MAX, and with the longest topic the MQTT buffer of 1024 bytes
  std::string worst = R"({"id":"12345678901234567890123456789012","commands":{)";
  for (int i = 0; i < HAIF_BUNDLE_MAX_COMMANDS; i++) worst += (i ? "," : "") + std::string("\"SetHeatpump") + std::string(30, 'A' + i) + "\":\"1\"";
  worst += "}}";
  CHECK(worst.size() <= HAIF_BUNDLE_MAX_PAYLOAD);
  std::string result = bundle(worst);
  CHECK(result.find("\"error\"") == std::string::npos);
  const size_t longestTopic = 127 + strlen("/commands/result");
  // fixed header (1) + remaining length (2) + topic length (2) + topic + payload
  CHECK(result.size() <= HAIF_RESULT_MAX && 1 + 2 + 2 + longestTopic + result.size() <= 1024);
  printf("worst case result: %zu bytes (limit %d), with the longest topic %zu of 1024\n", result.size(), HAIF_RESULT_MAX, 5 + longestTopic + result.size());
  // and the worst case answer to the longest input of the bundle: also the longest rejected names
  std::string worstInvalid = R"({"id":"12345678901234567890123456789012","commands":{)";
  for (int i = 0; i < HAIF_BUNDLE_MAX_COMMANDS; i++) worstInvalid += (i ? "," : "") + std::string("\"SetSmartGridMode") + std::string(40, 'a' + i) + "\":\"1\"";
  worstInvalid += "}}";
  CHECK(worstInvalid.size() <= HAIF_BUNDLE_MAX_PAYLOAD);
  result = bundle(worstInvalid);
  CHECK(result.size() <= HAIF_RESULT_MAX);

  char reason[HAIF_REASON_LEN];
  haif_reason(HAIF_CMD_ACCEPTED, reason, sizeof(reason));
  CHECK_EQ(reason, "accepted");
  haif_reason(200, reason, sizeof(reason));
  CHECK_EQ(reason, "unknown_command");
  for (int i = 0; i < HAIF_CMD_COUNT; i++) {
    haif_reason(i, reason, sizeof(reason));
    CHECK(strlen(reason) > 0 && strlen(reason) < HAIF_REASON_LEN);
  }
}

static void testInfo() {
  char out[HAIF_INFO_MAX];
  CHECK(haif_info(out, sizeof(out), "4.4.1-st03psn.2", "esp8266", "", "flowlimit,access,bundle") > 0);
  CHECK_EQ(out, R"({"version":"4.4.1-st03psn.2","board":"esp8266","model":null,"capabilities":["flowlimit","access","bundle"]})");
  CHECK(haif_info(out, sizeof(out), "Local \"build\"", "esp32", "E2 CF 0B 13 33 32 D2 0C 4B 05", "a,,b,") > 0);
  CHECK_EQ(out, R"({"version":"Local \"build\"","board":"esp32","model":"E2 CF 0B 13 33 32 D2 0C 4B 05","capabilities":["a","b"]})");
  CHECK(haif_info(out, sizeof(out), "v", "esp32", NULL, "") > 0);
  CHECK_EQ(out, R"({"version":"v","board":"esp32","model":null,"capabilities":[]})");
  CHECK(haif_info(out, 20, "4.4.1-st03psn.2", "esp8266", "", "flowlimit") == 0);
}

static void testFailsafe() {
  struct failsafe_t fs;
  failsafe_init(&fs);
  CHECK(fs.state == FAILSAFE_DISABLED);
  // disabled: a heartbeat does not count, nothing fires
  failsafe_heartbeat(&fs, 0);
  CHECK(failsafe_update(&fs, false, 15, 100) == 0 && fs.state == FAILSAFE_DISABLED);
  // switched on: never armed (3) until the first heartbeat, also after days
  CHECK(failsafe_update(&fs, true, 15, 200) == 0 && fs.state == FAILSAFE_WAITING);
  for (uint32_t t = 200; t < 200u + 10u * 86400000u; t += 60000u) {
    if (failsafe_update(&fs, true, 15, t)) {
      CHECK(!"fired without a heartbeat");
      break;
    }
  }
  CHECK(fs.state == FAILSAFE_WAITING);
  // armed, fires once at the timeout
  failsafe_heartbeat(&fs, 1000000);
  CHECK(fs.state == FAILSAFE_ARMED);
  CHECK(failsafe_update(&fs, true, 15, 1000000 + 15 * 60000 - 1) == 0 && fs.state == FAILSAFE_ARMED);
  CHECK(failsafe_update(&fs, true, 15, 1000000 + 15 * 60000) == 1 && fs.state == FAILSAFE_TRIGGERED);
  int fired = 0;
  for (uint32_t t = 1000000 + 15 * 60000; t < 1000000u + 3u * 86400000u; t += 1000u) fired += failsafe_update(&fs, true, 15, t);
  CHECK(fired == 0 && fs.state == FAILSAFE_TRIGGERED);
  // a heartbeat arms it again, a heartbeat within the timeout keeps it armed
  failsafe_heartbeat(&fs, 5000000);
  CHECK(fs.state == FAILSAFE_ARMED);
  for (uint32_t t = 5000000; t < 5000000u + 60u * 60000u; t += 5u * 60000u) {
    failsafe_heartbeat(&fs, t);
    CHECK(failsafe_update(&fs, true, 15, t + 14 * 60000) == 0);
  }
  CHECK(fs.state == FAILSAFE_ARMED);
  // across the millis() wrap
  failsafe_heartbeat(&fs, 0xFFFFFFFFu - 5u * 60000u);
  CHECK(failsafe_update(&fs, true, 15, 0xFFFFFFFFu) == 0);
  CHECK(failsafe_update(&fs, true, 15, 9u * 60000u - 1u) == 0 && fs.state == FAILSAFE_ARMED);  // 14 min + 59.999 s
  CHECK(failsafe_update(&fs, true, 15, 10u * 60000u) == 1 && fs.state == FAILSAFE_TRIGGERED);
  // a stale timestamp in the triggered state: no second time after the wrap
  fired = 0;
  for (uint64_t t = 10u * 60000u; t < 10u * 60000u + 0x100000000ull + 3600000u; t += 997u * 1000u) fired += failsafe_update(&fs, true, 15, (uint32_t)t);
  CHECK(fired == 0);
  // switched off: 0, a heartbeat does not arm, switched on again: 3 until the next heartbeat
  CHECK(failsafe_update(&fs, false, 15, 1) == 0 && fs.state == FAILSAFE_DISABLED);
  failsafe_heartbeat(&fs, 2);
  CHECK(fs.state == FAILSAFE_DISABLED);
  CHECK(failsafe_update(&fs, true, 15, 3) == 0 && fs.state == FAILSAFE_WAITING);
  // switched off while armed: does not fire later
  failsafe_heartbeat(&fs, 10);
  CHECK(failsafe_update(&fs, false, 15, 20) == 0);
  CHECK(failsafe_update(&fs, false, 15, 10 + 20 * 60000) == 0 && fs.state == FAILSAFE_DISABLED);
  // saving the settings while armed: the (new, shorter) timeout counts from the save, not from the last heartbeat
  failsafe_init(&fs);
  failsafe_update(&fs, true, 60, 0);
  failsafe_heartbeat(&fs, 0);
  CHECK(failsafe_update(&fs, true, 60, 30 * 60000) == 0);
  failsafe_restart(&fs, 30 * 60000);  // timeout lowered to 15 minutes, 30 minutes after the heartbeat
  CHECK(failsafe_update(&fs, true, 15, 30 * 60000) == 0 && fs.state == FAILSAFE_ARMED);
  CHECK(failsafe_update(&fs, true, 15, 45 * 60000 - 1) == 0);
  CHECK(failsafe_update(&fs, true, 15, 45 * 60000) == 1);
  // not while waiting or triggered: a save never arms it
  failsafe_restart(&fs, 50 * 60000);
  CHECK(fs.state == FAILSAFE_TRIGGERED && failsafe_update(&fs, true, 15, 100 * 60000) == 0);
  failsafe_init(&fs);
  failsafe_update(&fs, true, 15, 0);
  failsafe_restart(&fs, 0);
  CHECK(fs.state == FAILSAFE_WAITING && failsafe_update(&fs, true, 15, 100 * 60000) == 0);
  // the timeout is clamped
  CHECK(failsafe_timeout(0) == FAILSAFE_TIMEOUT_DEFAULT && failsafe_timeout(-5) == FAILSAFE_TIMEOUT_DEFAULT);
  CHECK(failsafe_timeout(1) == 2 && failsafe_timeout(2) == 2 && failsafe_timeout(1440) == 1440 && failsafe_timeout(1441) == 1440 && failsafe_timeout(100000) == 1440);
  failsafe_init(&fs);
  failsafe_update(&fs, true, 1, 0);
  failsafe_heartbeat(&fs, 0);
  CHECK(failsafe_update(&fs, true, 1, 2 * 60000 - 1) == 0);  // 1 minute counts as 2
  CHECK(failsafe_update(&fs, true, 1, 2 * 60000) == 1);
  failsafe_init(&fs);
  failsafe_update(&fs, true, 60000, 0);
  failsafe_heartbeat(&fs, 0);
  CHECK(failsafe_update(&fs, true, 60000, 1440u * 60000u - 1u) == 0);  // at most 24 h
  CHECK(failsafe_update(&fs, true, 60000, 1440u * 60000u) == 1);
}

static std::vector<std::pair<std::string, std::string>> entries;
static bool collect(const char *name, char *value, void *ctx) {
  CHECK(ctx == (void *)&entries);
  entries.push_back({ name, value });
  return true;
}
static int parse(const char *list, std::string *err = nullptr) {
  entries.clear();
  char buffer[160];
  int n = failsafe_list_parse(list, collect, &entries, buffer, sizeof(buffer));
  if (err) *err = buffer;
  return n;
}
static int checkCtx = 7;
static uint8_t fakeCheck(const char *name, const char *value, void *ctx) {
  CHECK(ctx == (void *)&checkCtx);
  uint8_t result = resultFor(name);
  if (result == HAIF_CMD_ACCEPTED && strcmp(name, "SetQuietMode") == 0 && strcmp(value, "9") == 0) return HAIF_CMD_INVALID_VALUE;
  return result == HAIF_CMD_INSTALLER_LOCKED || result == HAIF_CMD_OPTIONAL_PCB_OFF || result == HAIF_CMD_NOT_SENT ? HAIF_CMD_ACCEPTED : result;
}

static void testList() {
  std::string err;
  CHECK(parse("SetZ1HeatRequestTemperature=0;SetQuietMode=0") == 2);
  CHECK(entries.size() == 2 && entries[0] == std::make_pair(std::string("SetZ1HeatRequestTemperature"), std::string("0")) && entries[1].first == "SetQuietMode");
  CHECK(parse(" SetQuietMode = 0 ; ;SetZ1HeatRequestTemperature= -2 ;") == 2);
  CHECK(entries.size() == 2 && entries[0].second == "0" && entries[1].second == "-2");
  CHECK(parse("") == 0 && entries.empty());
  CHECK(parse(" ; ; ") == 0 && entries.empty());
  CHECK(parse(NULL) == 0);
  CHECK(parse("SetQuietMode") == -1 && entries.empty());
  CHECK(parse("SetQuietMode=0;SetPowerfulMode", &err) == -1 && entries.empty());  // nothing runs on a bad list
  CHECK(err.find("entry 2") != std::string::npos);
  CHECK(parse("SetQuietMode=") == -1);
  CHECK(parse("=1") == -1);
  CHECK(parse("Set Quiet=1") == -1);
  CHECK(parse("Set_Quiet=1") == -1);
  CHECK(parse("SetQuietMode=1=2") == 1 && entries[0].second == "1=2");  // split at the first '='
  CHECK(parse((std::string(FAILSAFE_NAME_MAX, 'S') + "=1").c_str()) == 1);
  CHECK(parse((std::string(FAILSAFE_NAME_MAX + 1, 'S') + "=1").c_str()) == -1);
  CHECK(parse(("S=" + std::string(FAILSAFE_VALUE_MAX, '1')).c_str()) == 1);
  CHECK(parse(("S=" + std::string(FAILSAFE_VALUE_MAX + 1, '1')).c_str()) == -1);
  std::string ten, eleven;
  for (int i = 0; i < FAILSAFE_MAX_COMMANDS; i++) ten += "SetA" + std::to_string(i) + "=1;";
  eleven = ten + "SetB=1";
  CHECK(parse(ten.c_str()) == FAILSAFE_MAX_COMMANDS);
  CHECK(parse(eleven.c_str(), &err) == -1 && entries.empty());
  CHECK(err.find("more than 10") != std::string::npos);
  std::string tooLong = "SetQuietMode=" + std::string(FAILSAFE_LIST_LEN, '1');
  CHECK(parse(tooLong.c_str()) == -1);
  // the check of the settings page
  char buffer[128];
  CHECK(failsafe_list_valid("", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK(failsafe_list_valid("SetZ1HeatRequestTemperature=0;SetQuietMode=0", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK(failsafe_list_valid("SetAntiFreezeMode=1;SetSmartGridMode=1", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK(!failsafe_list_valid("SetQuietMode=0;SetNoSuch=1", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK_EQ(buffer, "SetNoSuch=1: unknown_command");
  CHECK(!failsafe_list_valid("SetQuietMode=9", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK_EQ(buffer, "SetQuietMode=9: invalid_value");
  CHECK(!failsafe_list_valid("SetSterilizationTemp=54", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK_EQ(buffer, "SetSterilizationTemp=54: invalid_value");
  CHECK(!failsafe_list_valid("SetQuietMode", fakeCheck, &checkCtx, buffer, sizeof(buffer)));
  CHECK(strstr(buffer, "expected Name=Value") != NULL);

  // log lines with outside text: no '"', '\\' or control characters (they break the websocket JSON)
  char line[] = "Failsafe: SetCurves={\"zone1\":1} a\\b\tc\nd\x7f ok";
  haif_log_safe(line);
  CHECK_EQ(line, "Failsafe: SetCurves={?zone1?:1} a?b?c?d? ok");
  char plain[] = "Failsafe: SetQuietMode=0 accepted";
  haif_log_safe(plain);
  CHECK_EQ(plain, "Failsafe: SetQuietMode=0 accepted");
}

// ---------------------------------------------------------------------------------------------------------------
// the glue

static int countTopic(const std::string &topic) {
  int n = 0;
  for (auto &p : sent) n += p.topic == topic;
  return n;
}

static void testGlueInfo() {
  sent.clear();
  connectedNow = false;
  publishInfo(true);
  CHECK(sent.empty());
  connectedNow = true;
  publishInfo(true);
  CHECK(sent.size() == 1);
#ifdef ESP8266
  const std::string expected = R"({"version":"4.4.1-st03psn.2","board":"esp8266","model":null,"capabilities":["flowlimit","access","bundle","failsafe",)"
                               R"("optional_pcb","opentherm","rules","1wire","s0"]})";
#else
  const std::string expected = R"({"version":"4.4.1-st03psn.2","board":"esp32","model":null,"capabilities":["flowlimit","access","bundle","failsafe",)"
                               R"("optional_pcb","opentherm","rules","1wire","s0","https","mqtt_tls","modbus","proxy","ethernet"]})";
#endif
  if (sent.size() == 1) {
    CHECK_EQ(sent[0].topic, "panasonic_heat_pump/info");
    CHECK_EQ(sent[0].payload, expected);
    CHECK(sent[0].retain);
    CHECK(sent[0].payload.find("SECRET") == std::string::npos);
  }
  // unchanged: not again (only on connect, force)
  publishInfo(false);
  CHECK(sent.size() == 1);
  // a valid data block: the model as <base>/main/Heat_Pump_Model shows it, published once
  actData[0] = 0x71;
  actData[1] = (char)0xc8;
  actData[2] = 0x01;
  const uint8_t model[10] = { 0xE2, 0xCF, 0x0B, 0x13, 0x33, 0x32, 0xD2, 0x0C, 0x4B, 0x05 };
  memcpy(&actData[129], model, 10);
  publishInfo(false);
  CHECK(sent.size() == 2 && sent.back().payload.find(R"("model":"E2 CF 0B 13 33 32 D2 0C 4B 05")") != std::string::npos && sent.back().retain);
  publishInfo(false);
  CHECK(sent.size() == 2);
  // a failed publish is retried
  actData[138] = 0x06;
  publishOk = false;
  publishInfo(false);
  publishOk = true;
  publishInfo(false);
  CHECK(sent.size() == 4 && sent.back().payload.find("4B 06") != std::string::npos);
  publishInfo(false);
  CHECK(sent.size() == 4);
  // a long topic base still fits
  strcpy(heishamonSettings.mqtt_topic_base, std::string(127, 'b').c_str());
  publishInfo(true);
  CHECK(sent.size() == 5 && sent.back().topic == std::string(127, 'b') + "/info");
  strcpy(heishamonSettings.mqtt_topic_base, "panasonic_heat_pump");
}

static void testGlueFailsafe() {
  const std::string stateTopic = "panasonic_heat_pump/failsafe/state";
  sent.clear();
  runs.clear();
  logs.clear();
  failsafe_init(&failsafe);
  heishamonSettings.failsafe = false;
  nowMs = 1000;
  failsafeLoop();
  CHECK(sent.size() == 1 && sent[0].topic == stateTopic && sent[0].payload == "0" && sent[0].retain);
  failsafeLoop();
  CHECK(sent.size() == 1);
  publishFailsafe(true);  // on (re)connect
  CHECK(sent.size() == 2 && sent[1].payload == "0");
  // switched on: 3, never fires without a heartbeat
  heishamonSettings.failsafe = true;
  heishamonSettings.failsafeTimeout = 15;
  strcpy(heishamonSettings.failsafeCommands, "SetZ1HeatRequestTemperature=0;SetNoSuch=1;SetQuietMode=0;SetCurves={\"a\":1}");
  failsafeLoop();
  CHECK(sent.size() == 3 && sent[2].payload == "3");
  for (int i = 0; i < 48 * 60; i++) {
    nowMs += 60000;
    failsafeLoop();
  }
  CHECK(runs.empty() && failsafe.state == FAILSAFE_WAITING);
  // the periodic update every updateAllTime seconds
  CHECK(countTopic(stateTopic) > 100);
  sent.clear();
  // heartbeat: 1
  failsafe_heartbeat(&failsafe, nowMs);
  failsafeLoop();
  CHECK(sent.size() == 1 && sent[0].payload == "1");
  // MQTT goes away: the time counts, the list is applied once through command_run(), in order, all entries
  connectedNow = false;
  nowMs += 15 * 60000 - 1;
  failsafeLoop();
  CHECK(runs.empty());
  nowMs += 1;
  failsafeLoop();
  CHECK(runs.size() == 4);
  if (runs.size() == 4) {
    CHECK(runs[0].name == "SetZ1HeatRequestTemperature" && runs[0].value == "0" && !runs[0].optionalPCB);
    CHECK(runs[1].name == "SetNoSuch" && runs[2].name == "SetQuietMode" && runs[2].value == "0");
    CHECK(runs[3].name == "SetCurves" && runs[3].value == "{\"a\":1}");  // the command gets the real value
  }
  bool logged = false, loggedUnknown = false, loggedCurves = false;
  for (auto &l : logs) {
    logged |= l.find("Failsafe: no heartbeat for 15 minutes") != std::string::npos;
    loggedCurves |= l == "Failsafe: SetCurves={?a?:1} accepted";
    loggedUnknown |= l == "Failsafe: SetNoSuch=1 unknown_command";
    CHECK(l.find('"') == std::string::npos);
  }
  CHECK(logged && loggedUnknown && loggedCurves);
  for (int i = 0; i < 600; i++) {
    nowMs += 60000;
    failsafeLoop();
  }
  CHECK(runs.size() == 4);
  // back: 2 is published (on connect, and by the poll)
  connectedNow = true;
  sent.clear();
  publishFailsafe(true);
  CHECK(sent.size() == 1 && sent[0].payload == "2" && sent[0].retain);
  // re-armed by the next heartbeat, nothing restored
  failsafe_heartbeat(&failsafe, nowMs);
  failsafeLoop();
  CHECK(sent.size() == 2 && sent[1].payload == "1" && runs.size() == 4);
  // the optional PCB setting is passed on
  heishamonSettings.optionalPCB = true;
  nowMs += 15 * 60000;
  failsafeLoop();
  CHECK(runs.size() == 8 && runs[4].optionalPCB);
  heishamonSettings.optionalPCB = false;
  // an empty list: logged, nothing sent
  strcpy(heishamonSettings.failsafeCommands, "");
  failsafe_heartbeat(&failsafe, nowMs);
  logs.clear();
  nowMs += 15 * 60000;
  failsafeLoop();
  CHECK(runs.size() == 8 && failsafe.state == FAILSAFE_TRIGGERED);
  CHECK(!logs.empty() && logs.back() == "Failsafe: the command list is empty, nothing sent");
  // an invalid list (only from an older config.json) is logged without its quotes
  strcpy(heishamonSettings.failsafeCommands, "SetQuietMode\"x");
  failsafe_heartbeat(&failsafe, nowMs);
  logs.clear();
  nowMs += 15 * 60000;
  failsafeLoop();
  CHECK(runs.size() == 8 && logs.size() == 2 && logs[1].find('"') == std::string::npos && logs[1].find("SetQuietMode?x") != std::string::npos);
  // switched off: 0
  heishamonSettings.failsafe = false;
  sent.clear();
  failsafeLoop();
  CHECK(sent.size() == 1 && sent[0].payload == "0");
}

static void testGlueBundle() {
  sent.clear();
  runs.clear();
  logs.clear();
  const std::string payload = R"({"id":"ha-7","commands":{"SetQuietMode":"1","SetNoSuch":"2"}})";
  mqttBundle(payload.data(), payload.size());
  CHECK(runs.size() == 2 && runs[0].name == "SetQuietMode" && runs[1].name == "SetNoSuch");
  CHECK(sent.size() == 1);
  if (sent.size() == 1) {
    CHECK_EQ(sent[0].topic, "panasonic_heat_pump/commands/result");
    CHECK_EQ(sent[0].payload, R"({"id":"ha-7","accepted":["SetQuietMode"],"rejected":[{"name":"SetNoSuch","reason":"unknown_command"}]})");
    CHECK(!sent[0].retain);
  }
  // a lost answer is logged
  publishOk = false;
  logs.clear();
  mqttBundle(payload.data(), payload.size());
  publishOk = true;
  bool logged = false;
  for (auto &l : logs) logged |= l == "Command bundle: the result could not be published";
  CHECK(logged);
  // the result is not logged itself (quotes in the websocket log, size of the MQTT log line)
  logs.clear();
  mqttBundle(payload.data(), payload.size());
  CHECK(logs.size() == 1 && logs[0] == "Command bundle: answered on commands/result");
  // the longest topic base
  strcpy(heishamonSettings.mqtt_topic_base, std::string(127, 'b').c_str());
  sent.clear();
  mqttBundle(payload.data(), payload.size());
  CHECK(sent.size() == 1 && sent[0].topic == std::string(127, 'b') + "/commands/result");
  strcpy(heishamonSettings.mqtt_topic_base, "panasonic_heat_pump");
}

int main() {
  testBundle();
  testInfo();
  testFailsafe();
  testList();
  testGlueInfo();
  testGlueFailsafe();
  testGlueBundle();
  if (failures) {
    fprintf(stderr, "%d failure(s)\n", failures);
    return 1;
  }
  printf("f2: all host checks passed\n");
  return 0;
}
