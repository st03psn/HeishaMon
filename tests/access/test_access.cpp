// Host test of publishAccess() (HeishaMon.ino): the function body is cut out of the sketch by
// run_tests.py into build/publish_access.inc and compiled here against small stubs.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define PROGMEM
#define PSTR(s) (s)
#define snprintf_P snprintf
#define strcpy_P strcpy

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
    sent.push_back({ topic, payload, retain });
    return publishOk;
  }
} mqtt_client;

struct {
  char mqtt_topic_base[40] = "panasonic_heat_pump";
  unsigned int updateAllTime = 300;
  uint8_t http_mode = 0;  // ESP32 setting, read through httpsHttpMode() (ESP8266: always 0)
} heishamonSettings;

static unsigned long nowMs = 1000;
unsigned long millis() { return nowMs; }
static bool loginOn = false;
bool webauth_login_on(void) { return loginOn; }
uint8_t webauth_http_mode(long v) { return (v == 1 || v == 2) ? (uint8_t)v : 0; }
uint8_t httpsHttpMode(void) { return webauth_http_mode(heishamonSettings.http_mode); }
static uint8_t httpsState = 0;
uint8_t httpsAccessState(void) { return httpsState; }
static std::string fp;
const char *httpsFingerprint(void) { return fp.c_str(); }

#include "build/publish_access.inc"

static int failures = 0;
#define CHECK(c)                                                       \
  do {                                                                 \
    if (!(c)) {                                                        \
      fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
      failures++;                                                      \
    }                                                                  \
  } while (0)

static void expectAll(const char *login, const char *https, const char *mode, const char *fingerprint) {
  CHECK(sent.size() == 4);
  if (sent.size() != 4) return;
  const char *topics[] = { "panasonic_heat_pump/access/login", "panasonic_heat_pump/access/https", "panasonic_heat_pump/access/http_mode",
                           "panasonic_heat_pump/access/fingerprint" };
  const char *payloads[] = { login, https, mode, fingerprint };
  for (int i = 0; i < 4; i++) {
    CHECK(sent[i].topic == topics[i]);
    CHECK(sent[i].payload == payloads[i]);
    CHECK(sent[i].retain);
  }
}

int main() {
  const std::string FP = "AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89:AB:CD:EF:01:23:45:67:89";

  // not connected: nothing
  connectedNow = false;
  publishAccess(true);
  CHECK(sent.empty());
  connectedNow = true;

  // on connect (force): all four, ESP8266-like defaults
  publishAccess(true);
  expectAll("0", "0", "0", "");
  sent.clear();

  // nothing changed: quiet
  nowMs += 1000;
  publishAccess(false);
  CHECK(sent.empty());

  // each change is published on the next pass
  loginOn = true;
  publishAccess(false);
  expectAll("1", "0", "0", "");
  sent.clear();
  heishamonSettings.http_mode = 1;
  publishAccess(false);
  expectAll("1", "0", "1", "");
  sent.clear();
  httpsState = 2;
  publishAccess(false);
  expectAll("1", "2", "1", "");
  sent.clear();
  httpsState = 1;
  fp = FP;
  publishAccess(false);
  expectAll("1", "1", "1", FP.c_str());
  sent.clear();
  fp[0] = 'C';  // a new certificate
  publishAccess(false);
  expectAll("1", "1", "1", fp.c_str());
  sent.clear();
  heishamonSettings.http_mode = 2;
  publishAccess(false);
  expectAll("1", "1", "2", fp.c_str());
  sent.clear();
  heishamonSettings.http_mode = 7;  // unknown stored value: On, as webauth treats it
  publishAccess(false);
  expectAll("1", "1", "0", fp.c_str());
  sent.clear();
  loginOn = false;
  httpsState = 0;
  publishAccess(false);
  expectAll("0", "0", "0", fp.c_str());
  sent.clear();
  publishAccess(false);
  CHECK(sent.empty());

  // periodic full update after updateAllTime seconds, also across the millis() wrap
  nowMs += 299 * 1000UL;
  publishAccess(false);
  CHECK(sent.empty());
  nowMs += 1000;
  publishAccess(false);
  CHECK(sent.size() == 4);
  sent.clear();
  nowMs = 0xFFFFFFFFUL - 500;
  publishAccess(true);
  sent.clear();
  nowMs += 1000;  // wrapped
  publishAccess(false);
  CHECK(sent.empty());

  // a failed publish is retried on the next pass, then quiet again
  publishOk = false;
  loginOn = true;
  publishAccess(false);
  CHECK(sent.size() == 4);
  sent.clear();
  publishOk = true;
  publishAccess(false);
  expectAll("1", "0", "0", fp.c_str());
  sent.clear();
  publishAccess(false);
  CHECK(sent.empty());

  // force always publishes
  publishAccess(true);
  CHECK(sent.size() == 4);

  if (failures) {
    fprintf(stderr, "%d failure(s)\n", failures);
    return 1;
  }
  printf("access: all host checks passed\n");
  return 0;
}
