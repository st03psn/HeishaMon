/*
  Host test: a long settings form field through the real webserver (HeishaMon/src/common/webserver.cpp, built by
  run_tests.py with the ESP8266 and the ESP32 buffer size) and the real cacheSettings() (cut out of
  webfunctions.cpp into build/cache.inc). The webserver hands a value longer than its buffer to the callback in
  several pieces of the same name; cacheSettings() must join them, in order, so saveSettings() sees one value.
  The list is then read as saveSettings() reads it (newest first, a later node of the same name would win) and the
  failsafe command list is parsed with the real failsafe_list_parse().
*/
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>

#include "webserver.h"
#include "haif.h"

static unsigned long now_ms = 1000;
unsigned long millis(void) { return ++now_ms; }
void log_message(char *) {}

// what cacheSettings() uses of Arduino
class String {
 public:
  std::string s;
  String &operator+=(const char *c) {
    s += c;
    return *this;
  }
  const char *c_str() const { return s.c_str(); }
  unsigned int length() const { return (unsigned int)s.size(); }
};
static struct {
  void printf(const char *, ...) {}
} Serial1;
static struct {
  void restart() { abort(); }
} ESP;
#include "build/settings_value_max.inc"  // #define SETTINGS_VALUE_MAX from webfunctions.h
struct websettings_t {
  String name;
  String value;
  struct websettings_t *next;
};
#include "build/cache.inc"

/* ---- fake client, as tests/webserver ---- */
static std::vector<std::string> pieces;
static size_t piece = 0, piece_at = 0;
static int f_write(const unsigned char *, int n) { return n; }
static int f_write_P(const char *, int n) { return n; }
static int f_available() { return piece < pieces.size(); }
static int f_connected() { return 1; }
static void f_stop() {}
static int f_read(uint8_t *b, int n) {
  std::string &p = pieces[piece];
  int l = (int)(p.size() - piece_at) < n ? (int)(p.size() - piece_at) : n;
  if (l > 0) memcpy(b, p.data() + piece_at, l);
  piece_at += l;
  if (piece_at >= p.size()) {
    piece++;
    piece_at = 0;
  }
  return l;
}
static WiFiClient fake = { f_write, f_write_P, f_available, f_connected, f_stop, f_read };

static int argEvents = 0;
static std::map<std::string, std::string> saved;  // as saveSettings() ends up with it
static int8_t callback(struct webserver_t *client, void *data) {
  switch (client->step) {
    case WEBSERVER_CLIENT_REQUEST:
      client->route = 110;
      return WEBSERVER_ACCEPT;
    case WEBSERVER_CLIENT_ARGS:
      argEvents++;
      return cacheSettings(client, (struct arguments_t *)data);
    case WEBSERVER_CLIENT_WRITE:
      if (client->content == 0) {
        // saveSettings(): newest first, every node writes its field, so for two nodes of one name the oldest wins
        saved.clear();
        for (struct websettings_t *t = (struct websettings_t *)client->userdata; t != NULL; t = t->next) saved[t->name.s] = t->value.s;
        while (client->userdata) {
          struct websettings_t *t = (struct websettings_t *)client->userdata;
          client->userdata = t->next;
          delete t;
        }
        webserver_send(client, 200, (char *)"text/plain", 2);
        webserver_send_content(client, (char *)"ok", 2);
      }
      return 0;
  }
  return 0;
}

static void run(const std::vector<std::string> &p) {
  pieces = p;
  piece = piece_at = 0;
  argEvents = 0;
  saved.clear();
  struct webserver_t *c = &clients[0].data;
  webserver_reset_client(c);
  c->client = &fake;
  c->callback = callback;
  c->step = WEBSERVER_CLIENT_CONNECTING;
  c->lastseen = millis();
  int idle = 0;
  for (int i = 0; i < 100000 && c->step != 0 && idle < 20; i++) {
    webserver_loop();
    if (piece >= pieces.size()) idle++;
  }
}

static int failures = 0;
#define CHECK(c, ...)                                     \
  do {                                                    \
    if (!(c)) {                                           \
      failures++;                                         \
      printf("FAIL %s:%d: %s\n  ", __FILE__, __LINE__, #c); \
      printf(__VA_ARGS__);                                \
      printf("\n");                                       \
    }                                                     \
  } while (0)

static std::string encode(const std::string &v) {
  std::string out;
  char tmp[4];
  for (unsigned char c : v) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
      out += (char)c;
    } else {
      snprintf(tmp, sizeof(tmp), "%%%02X", c);
      out += tmp;
    }
  }
  return out;
}

static std::string request(const std::string &body) {
  return "POST /savesettings HTTP/1.1\r\nHost: x\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " + std::to_string(body.size()) +
         "\r\n\r\n" + body;
}

static std::vector<std::pair<std::string, std::string>> entries;
static bool collect(const char *name, char *value, void *) {
  entries.push_back({ name, value });
  return true;
}

// the form posted whole, split in two at every offset and byte by byte: always the same fields
static void check(const std::string &what, const std::vector<std::pair<std::string, std::string>> &fields) {
  std::string body;
  for (auto &f : fields) body += (body.empty() ? "" : "&") + f.first + "=" + encode(f.second);
  const std::string req = request(body);
  std::vector<std::vector<std::string>> feeds = { { req } };
  for (size_t s = 1; s < req.size(); s++) feeds.push_back({ req.substr(0, s), req.substr(s) });
  std::vector<std::string> bytes;
  for (char ch : req) bytes.push_back(std::string(1, ch));
  feeds.push_back(bytes);
  int bad = 0, maxEvents = 0;
  for (auto &feed : feeds) {
    run(feed);
    maxEvents = argEvents > maxEvents ? argEvents : maxEvents;
    bool ok = saved.size() == fields.size();
    for (auto &f : fields) ok = ok && saved.count(f.first) && saved[f.first] == f.second;
    if (!ok && bad++ == 0) {
      printf("  %s (%zu pieces):\n", what.c_str(), feed.size());
      for (auto &f : fields) printf("    %s: got '%s'\n         want '%s'\n", f.first.c_str(), saved[f.first].c_str(), f.second.c_str());
    }
  }
  CHECK(bad == 0, "%s: %d of %zu feeds differ", what.c_str(), bad, feeds.size());
  printf("%s: %zu bytes of body, up to %d argument events, %zu feeds ok\n", what.c_str(), body.size(), maxEvents, feeds.size() - bad);
}

int main() {
  webserver_start(80, callback, 0);
  // the list of the review, and a longer one (151 / 190 characters, with '=' and ';' urlencoded: 3 bytes each)
  const std::string review = "SetQuietMode=0;SetZ1HeatRequestTemperature=-5;SetZ2HeatRequestTemperature=0;SetPowerfulMode=0;SetHolidayMode=0";
  const std::string longest = "SetZ1HeatRequestTemperature=-5;SetZ2HeatRequestTemperature=-5;SetZ1CoolRequestTemperature=5;SetQuietMode=3;"
                              "SetQuietModePriority=1;SetPowerfulMode=0;SetHolidayMode=0;SetDHWTemp=48";
  CHECK(longest.size() < FAILSAFE_LIST_LEN && longest.size() > 150, "%zu", longest.size());
  check("review list", { { "failsafe", "enabled" }, { "failsafe_timeout", "15" }, { "failsafe_commands", review } });
  // a field of every length in front, so the buffer boundaries fall into every place of names and values
  for (int pad = 0; pad <= WEBSERVER_BUFFER_SIZE + 4; pad += (WEBSERVER_BUFFER_SIZE > 128 ? 7 : 1)) {
    check("padded " + std::to_string(pad),
          { { "wifi_hostname", std::string(pad, 'h') }, { "failsafe_commands", longest }, { "ntp_servers", "pool.ntp.org,time.example.org" } });
  }
  // other long fields are joined too, and short ones stay as they are
  check("long ntp", { { "ntp_servers", std::string(250, 'n') + ".org" }, { "description", "a b&c=d;e%f" }, { "logMqtt", "enabled" } });

  // the joined list is the one that is checked and stored
  run({ request("failsafe_commands=" + encode(longest)) });
  entries.clear();
  char err[128];
  CHECK(failsafe_list_parse(saved["failsafe_commands"].c_str(), collect, NULL, err, sizeof(err)) == 8 && entries.size() == 8, "%s", err);
  CHECK(entries.size() == 8 && entries[7].first == "SetDHWTemp" && entries[7].second == "48", "last entry");

  // a value is kept up to SETTINGS_VALUE_MAX characters, the rest is dropped (longer than any setting)
  run({ request("ntp_servers=" + std::string(SETTINGS_VALUE_MAX + 300, 'x') + "&logMqtt=enabled") });
  CHECK(saved["ntp_servers"].size() == SETTINGS_VALUE_MAX && saved["logMqtt"] == "enabled", "%zu", saved["ntp_servers"].size());
  // an empty value between two others
  run({ request("a=1&b=&c=1") });
  CHECK(saved.size() == 3 && saved["a"] == "1" && saved["b"] == "" && saved["c"] == "1", "%zu", saved.size());

  if (failures) {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  printf("cache (buffer %d): all checks passed\n", WEBSERVER_BUFFER_SIZE);
  return 0;
}
