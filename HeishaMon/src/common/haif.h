/*
 * Interface to the Home Assistant integration (and any other controller), pure code without hardware so it can be
 * tested on the host (tests/f2/run_tests.py):
 *
 *  - result codes of one command, as the command path (command_run() / command_check() in commands.cpp) can tell
 *    them, and their reason names in the MQTT result;
 *  - the command bundle: <base>/commands/bundle carries {"id":"..","commands":{"SetX":"1",..}}, each command goes
 *    through the same path as <base>/commands/SetX, the answer on <base>/commands/result lists what was accepted
 *    and what was rejected (and why);
 *  - the self report <base>/info (version, board, heat pump model, capabilities);
 *  - the failsafe: without a heartbeat on <base>/failsafe/heartbeat for the timeout, a configured command list
 *    ("SetZ1HeatRequestTemperature=0;SetQuietMode=0") is applied once.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */

#ifndef _HAIF_H_
#define _HAIF_H_

#include <stdint.h>
#include <stddef.h>

// The result of one command. Only what the command path really knows: a CMD_NUMBER / CMD_CHOICE command (most
// on/off and temperature commands) takes any payload (the leading digits, else 0), so it is always "accepted".
#define HAIF_CMD_ACCEPTED 0          // datagram built and handed to send_command() (sent, buffered or queued); an
                                     // optional PCB command: the value is set and goes out with the next PCB answer
#define HAIF_CMD_UNKNOWN 1           // no command of that name
#define HAIF_CMD_INVALID_VALUE 2     // the command refused the payload (checked commands, SetOperationMode, ...)
#define HAIF_CMD_INSTALLER_LOCKED 3  // installer command while the topic group "Installer settings" is off
#define HAIF_CMD_OPTIONAL_PCB_OFF 4  // optional PCB command while "Emulate optional PCB" is off
#define HAIF_CMD_NOT_SENT 5          // built, but not sent: listen only mode or the command buffer is full
#define HAIF_CMD_COUNT 6

// the reason name of a result in the result message ("accepted" for HAIF_CMD_ACCEPTED), copied to out
void haif_reason(uint8_t result, char *out, size_t out_size);
#define HAIF_REASON_LEN 20  // the longest reason name with the terminating NUL

// Command bundle limits. The MQTT buffer is 1024 bytes (topic and payload): a longer message is dropped by
// PubSubClient before HeishaMon sees it, so it gets no result at all.
#define HAIF_BUNDLE_MAX_PAYLOAD 768  // longer: error "oversize", nothing applied
#define HAIF_BUNDLE_MAX_COMMANDS 10  // more: error "too_many_commands", nothing applied (= the command buffer)
#define HAIF_BUNDLE_ID_MAX 32        // id: 1..32 printable ASCII characters, no '"' or '\'
#define HAIF_VALUE_MAX 255           // the payload of one command (as text) in the bundle
#define HAIF_NAME_ECHO_MAX 28        // a rejected name is echoed with at most this many characters, others as '?'
// the longest result message: id, 10 rejected entries with the longest name and reason
#define HAIF_RESULT_MAX 900

// Runs one command (name, payload as text: a writable buffer of HAIF_VALUE_MAX + 1) and returns HAIF_CMD_*.
typedef uint8_t (*haif_run_t)(const char *name, char *value, void *ctx);

// Process one bundle message and write the result message (NUL terminated JSON, at most HAIF_RESULT_MAX
// characters) to out, out_size > HAIF_RESULT_MAX. Returns the length, 0 when the memory ran out (no result then).
// The commands run in the order given, an unknown or refused entry does not stop the others.
size_t haif_bundle(const char *payload, size_t length, haif_run_t run, void *ctx, char *out, size_t out_size);

// The self report <base>/info: {"version":..,"board":..,"model":..|null,"capabilities":[..]}. Never a setting or a
// secret: only these arguments. model NULL or "": not known yet (null). capabilities: comma separated
// ("flowlimit,access,bundle"). Returns the length, 0 when it does not fit or the memory ran out.
#define HAIF_INFO_MAX 320
size_t haif_info(char *out, size_t out_size, const char *version, const char *board, const char *model, const char *capabilities);

// Failsafe
#define FAILSAFE_DISABLED 0   // switched off
#define FAILSAFE_ARMED 1      // a heartbeat was seen within the timeout
#define FAILSAFE_TRIGGERED 2  // no heartbeat for the timeout: the command list was applied (once)
#define FAILSAFE_WAITING 3    // switched on, but no heartbeat since boot (or since it was switched on): never fires

#define FAILSAFE_TIMEOUT_DEFAULT 15  // minutes
#define FAILSAFE_TIMEOUT_MIN 2
#define FAILSAFE_TIMEOUT_MAX 1440
#define FAILSAFE_LIST_LEN 192    // the command list setting, with the terminating NUL
#define FAILSAFE_MAX_COMMANDS 10 // entries in the list (= the command buffer)
#define FAILSAFE_NAME_MAX 28     // the longest command name
#define FAILSAFE_VALUE_MAX 63    // the longest value of an entry

struct failsafe_t {
  uint8_t state;
  uint32_t last;  // millis() of the last heartbeat, only used while armed
};

void failsafe_init(struct failsafe_t *fs);
// a heartbeat (any payload): arms the failsafe when it is switched on, also after it fired; nothing is restored
void failsafe_heartbeat(struct failsafe_t *fs, uint32_t now);
// polled from loop() (also while MQTT is down, so that time counts): returns 1 exactly once when the armed
// failsafe saw no heartbeat for timeout minutes; the caller then applies the command list. A timeout outside
// FAILSAFE_TIMEOUT_MIN..MAX is clamped.
int failsafe_update(struct failsafe_t *fs, bool enabled, uint16_t timeout_minutes, uint32_t now);
uint16_t failsafe_timeout(long minutes);  // the setting, clamped (0 or missing: the default)

// The command list "Name=Value;Name=Value": entries separated by ';', spaces around names and values are ignored,
// empty entries are skipped. Calls entry() for each (name and value NUL terminated, writable) in order. Returns
// the number of entries, or -1 on a syntax error (no '=', empty or too long name or value, a name of other
// characters than letters and digits, too many entries, list too long); err then says which entry.
typedef bool (*failsafe_entry_t)(const char *name, char *value, void *ctx);
int failsafe_list_parse(const char *list, failsafe_entry_t entry, void *ctx, char *err, size_t err_size);
// Checks the list for the settings page: the syntax, and every entry with check() (command_check(): HAIF_CMD_*).
// Returns true when all entries are HAIF_CMD_ACCEPTED, else false and err says which entry and why.
typedef uint8_t (*failsafe_check_t)(const char *name, const char *value, void *ctx);
bool failsafe_list_valid(const char *list, failsafe_check_t check, void *ctx, char *err, size_t err_size);

// The settings were saved: while armed the timeout starts again now, so a shorter timeout does not fire at once
// because the last heartbeat is already older than the new timeout.
void failsafe_restart(struct failsafe_t *fs, uint32_t now);

// For a log line that echoes outside text (command list, payloads): '"', '\' and control characters become '?'.
// log_message() puts the line unescaped into a JSON string for the websocket.
void haif_log_safe(char *text);

#endif
