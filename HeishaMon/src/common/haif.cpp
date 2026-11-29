/*
  Interface to the Home Assistant integration: command bundle, self report, failsafe (see haif.h).

  This Source Code Form is subject to the terms of the Mozilla Public
  License, v. 2.0. If a copy of the MPL was not distributed with this
  file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/
#ifdef __linux__
  #include <stdio.h>
  #include <string.h>
  #define PROGMEM
  #define PSTR(x) (x)
  #define snprintf_P snprintf
  #define strncpy_P strncpy
  #include <stdlib.h>
#else
  #include <Arduino.h>
#endif
#include <ArduinoJson.h>
#include "haif.h"

static const char reasonNames[HAIF_CMD_COUNT][HAIF_REASON_LEN] PROGMEM = {
  "accepted", "unknown_command", "invalid_value", "installer_locked", "optional_pcb_off", "not_sent",
};

void haif_reason(uint8_t result, char *out, size_t out_size) {
  if (out_size == 0) return;
  if (result >= HAIF_CMD_COUNT) result = HAIF_CMD_UNKNOWN;
  strncpy_P(out, reasonNames[result], out_size - 1);
  out[out_size - 1] = '\0';
}

// the error of a bundle that is rejected as a whole (nothing applied)
static size_t bundleError(const char *id, const char *error, char *out, size_t out_size) {
  JsonDocument doc;
  if (id != NULL) {
    doc["id"] = id;
  } else {
    doc["id"] = nullptr;
  }
  doc["accepted"].to<JsonArray>();
  doc["rejected"].to<JsonArray>();
  doc["error"] = (char *)error;  // char *: copied (the text is a local copy of a PROGMEM string)
  if (doc.overflowed()) return 0;
  return serializeJson(doc, out, out_size);
}

static bool validId(const char *id) {
  const size_t length = strlen(id);
  if (length == 0 || length > HAIF_BUNDLE_ID_MAX) return false;
  for (size_t i = 0; i < length; i++) {
    const unsigned char c = (unsigned char)id[i];
    if (c < 0x20 || c > 0x7e || c == '"' || c == '\\') return false;
  }
  return true;
}

// a name as it is echoed in the result: at most HAIF_NAME_ECHO_MAX characters, letters, digits and '_' only
static void echoName(const char *name, char *out) {
  size_t i = 0;
  for (; name[i] != '\0' && i < HAIF_NAME_ECHO_MAX; i++) {
    const char c = name[i];
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    out[i] = plain ? c : '?';
  }
  out[i] = '\0';
}

// the payload of one command as text: a string as it is, a number or an object / array (SetCurves) as JSON,
// true / false as 1 / 0. false: null, or longer than HAIF_VALUE_MAX.
static bool valueText(JsonVariant value, char *out) {
  if (value.isNull()) return false;
  if (value.is<bool>()) {
    strcpy(out, value.as<bool>() ? "1" : "0");
    return true;
  }
  if (value.is<const char *>()) {
    const char *text = value.as<const char *>();
    if (strlen(text) > HAIF_VALUE_MAX) return false;
    strcpy(out, text);
    return true;
  }
  if (measureJson(value) > HAIF_VALUE_MAX) return false;
  serializeJson(value, out, HAIF_VALUE_MAX + 1);
  return true;
}

size_t haif_bundle(const char *payload, size_t length, haif_run_t run, void *ctx, char *out, size_t out_size) {
  char error[24];
  if (out_size <= HAIF_RESULT_MAX) return 0;
  if (length > HAIF_BUNDLE_MAX_PAYLOAD) {
    strncpy_P(error, PSTR("oversize"), sizeof(error));
    return bundleError(NULL, error, out, out_size);
  }
  JsonDocument doc;
  DeserializationError parsed = deserializeJson(doc, payload, length, DeserializationOption::NestingLimit(6));
  if (parsed == DeserializationError::NoMemory) return 0;
  JsonObject root = doc.as<JsonObject>();
  if (parsed || root.isNull()) {
    strncpy_P(error, PSTR("invalid_json"), sizeof(error));
    return bundleError(NULL, error, out, out_size);
  }
  JsonVariant idValue = root["id"];
  const char *id = idValue.is<const char *>() ? idValue.as<const char *>() : NULL;
  if (id == NULL || !validId(id)) {
    strncpy_P(error, PSTR("invalid_id"), sizeof(error));
    return bundleError(NULL, error, out, out_size);
  }
  JsonObject commands = root["commands"].as<JsonObject>();
  if (commands.isNull() || commands.size() == 0) {
    strncpy_P(error, PSTR("no_commands"), sizeof(error));
    return bundleError(id, error, out, out_size);
  }
  if (commands.size() > HAIF_BUNDLE_MAX_COMMANDS) {
    strncpy_P(error, PSTR("too_many_commands"), sizeof(error));
    return bundleError(id, error, out, out_size);
  }

  JsonDocument result;
  result["id"] = id;
  JsonArray accepted = result["accepted"].to<JsonArray>();
  JsonArray rejected = result["rejected"].to<JsonArray>();
  char name[HAIF_NAME_ECHO_MAX + 1];
  char reason[HAIF_REASON_LEN];
  char *value = (char *)malloc(HAIF_VALUE_MAX + 1);  // heap: the MQTT callback already has the payload on the stack
  if (value == NULL) return 0;
  for (JsonPair entry : commands) {
    const char *key = entry.key().c_str();
    uint8_t code = HAIF_CMD_INVALID_VALUE;
    if (valueText(entry.value(), value)) {
      code = run(key, value, ctx);
    }
    echoName(key, name);
    if (code == HAIF_CMD_ACCEPTED) {
      accepted.add((char *)name);  // char *: copied, name is reused for the next entry
    } else {
      JsonObject item = rejected.add<JsonObject>();
      item["name"] = (char *)name;
      haif_reason(code, reason, sizeof(reason));
      item["reason"] = (char *)reason;
    }
  }
  free(value);
  if (result.overflowed()) return 0;
  return serializeJson(result, out, out_size);
}

size_t haif_info(char *out, size_t out_size, const char *version, const char *board, const char *model, const char *capabilities) {
  JsonDocument doc;
  doc["version"] = version;
  doc["board"] = board;
  if (model != NULL && model[0] != '\0') {
    doc["model"] = model;
  } else {
    doc["model"] = nullptr;
  }
  JsonArray list = doc["capabilities"].to<JsonArray>();
  char item[24];
  const char *start = capabilities;
  while (start != NULL && *start != '\0') {
    const char *end = strchr(start, ',');
    size_t length = end == NULL ? strlen(start) : (size_t)(end - start);
    if (length > 0 && length < sizeof(item)) {
      memcpy(item, start, length);
      item[length] = '\0';
      list.add((char *)item);  // char *: copied
    }
    start = end == NULL ? NULL : end + 1;
  }
  if (doc.overflowed() || measureJson(doc) >= out_size) return 0;
  return serializeJson(doc, out, out_size);
}

void failsafe_init(struct failsafe_t *fs) {
  fs->state = FAILSAFE_DISABLED;
  fs->last = 0;
}

void failsafe_heartbeat(struct failsafe_t *fs, uint32_t now) {
  if (fs->state == FAILSAFE_DISABLED) return;  // switched off: a heartbeat before it is switched on does not count
  fs->state = FAILSAFE_ARMED;
  fs->last = now;
}

uint16_t failsafe_timeout(long minutes) {
  if (minutes <= 0) return FAILSAFE_TIMEOUT_DEFAULT;
  if (minutes < FAILSAFE_TIMEOUT_MIN) return FAILSAFE_TIMEOUT_MIN;
  if (minutes > FAILSAFE_TIMEOUT_MAX) return FAILSAFE_TIMEOUT_MAX;
  return (uint16_t)minutes;
}

int failsafe_update(struct failsafe_t *fs, bool enabled, uint16_t timeout_minutes, uint32_t now) {
  if (!enabled) {
    fs->state = FAILSAFE_DISABLED;
    return 0;
  }
  if (fs->state == FAILSAFE_DISABLED) {
    fs->state = FAILSAFE_WAITING;  // never fires before the first heartbeat
    return 0;
  }
  // only while armed: the time since the last heartbeat (unsigned difference, right across the millis() wrap;
  // the timeout is at most 24 h, far below the 49.7 days of the wrap)
  if (fs->state != FAILSAFE_ARMED) return 0;
  const uint32_t timeout = (uint32_t)failsafe_timeout(timeout_minutes) * 60000UL;
  if ((uint32_t)(now - fs->last) < timeout) return 0;
  fs->state = FAILSAFE_TRIGGERED;
  return 1;
}

static char *trim(char *text) {
  while (*text == ' ' || *text == '\t') text++;
  size_t length = strlen(text);
  while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\t')) text[--length] = '\0';
  return text;
}

int failsafe_list_parse(const char *list, failsafe_entry_t entry, void *ctx, char *err, size_t err_size) {
  if (err_size > 0) err[0] = '\0';
  if (list == NULL) return 0;
  if (strlen(list) >= FAILSAFE_LIST_LEN) {
    snprintf_P(err, err_size, PSTR("the list is longer than %d characters"), FAILSAFE_LIST_LEN - 1);
    return -1;
  }
  // two passes: first the syntax of the whole list, then the entries, so a bad list runs nothing
  for (int pass = 0; pass < 2; pass++) {
    char copy[FAILSAFE_LIST_LEN];
    strcpy(copy, list);
    int count = 0;
    char *next = copy;
    while (next != NULL) {
      char *part = next;
      char *end = strchr(part, ';');
      if (end != NULL) {
        *end = '\0';
        next = end + 1;
      } else {
        next = NULL;
      }
      part = trim(part);
      if (*part == '\0') continue;
      char *equals = strchr(part, '=');
      if (equals == NULL) {
        snprintf_P(err, err_size, PSTR("entry %d '%s': expected Name=Value"), count + 1, part);
        return -1;
      }
      *equals = '\0';
      char *name = trim(part);
      char *value = trim(equals + 1);
      const size_t nameLength = strlen(name);
      bool plain = nameLength > 0 && nameLength <= FAILSAFE_NAME_MAX;
      for (size_t i = 0; plain && i < nameLength; i++) {
        const char c = name[i];
        plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
      }
      if (!plain) {
        snprintf_P(err, err_size, PSTR("entry %d: '%s' is not a command name"), count + 1, name);
        return -1;
      }
      if (*value == '\0' || strlen(value) > FAILSAFE_VALUE_MAX) {
        snprintf_P(err, err_size, PSTR("entry %d %s: the value is empty or longer than %d characters"), count + 1, name, FAILSAFE_VALUE_MAX);
        return -1;
      }
      if (++count > FAILSAFE_MAX_COMMANDS) {
        snprintf_P(err, err_size, PSTR("more than %d entries"), FAILSAFE_MAX_COMMANDS);
        return -1;
      }
      if (pass == 1 && entry != NULL && !entry(name, value, ctx)) return count;
    }
    if (pass == 1) return count;
  }
  return 0;
}

struct listCheck {
  failsafe_check_t check;
  void *ctx;
  char *err;
  size_t err_size;
  bool ok;
};

static bool checkEntry(const char *name, char *value, void *ctx) {
  struct listCheck *c = (struct listCheck *)ctx;
  const uint8_t result = c->check(name, value, c->ctx);
  if (result == HAIF_CMD_ACCEPTED) return true;
  char reason[HAIF_REASON_LEN];
  haif_reason(result, reason, sizeof(reason));
  snprintf_P(c->err, c->err_size, PSTR("%s=%s: %s"), name, value, reason);
  c->ok = false;
  return false;
}

bool failsafe_list_valid(const char *list, failsafe_check_t check, void *ctx, char *err, size_t err_size) {
  struct listCheck c = { check, ctx, err, err_size, true };
  if (failsafe_list_parse(list, checkEntry, &c, err, err_size) < 0) return false;
  return c.ok;
}

void failsafe_restart(struct failsafe_t *fs, uint32_t now) {
  if (fs->state == FAILSAFE_ARMED) fs->last = now;
}

void haif_log_safe(char *text) {
  for (; *text != '\0'; text++) {
    const unsigned char c = (unsigned char)*text;
    if (c < 0x20 || c == 0x7f || c == '"' || c == '\\') *text = '?';
  }
}
