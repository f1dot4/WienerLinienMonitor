#ifndef __ECO_SCHEDULER_H__
#define __ECO_SCHEDULER_H__

#include <Arduino.h>
#include <time.h>

#include "config.h"

struct NightWindow {
    bool valid;
    int start_minutes;
    int end_minutes;
};

enum class PresenceState {
    Unknown = 0,
    On,
    Off
};

struct PollResult {
    bool ok;
    int http_code;
    PresenceState presence;
    String state_text;
    String detail;
};

struct TzCheckResult {
    bool valid;
    String detail;
};

/**
 * @brief Parse a "HH:MM-HH:MM" night window string into minute offsets.
 *        Returns valid=false if blank, malformed, out of range, or start == end.
 */
NightWindow parse_night_window(const String& text);

/**
 * @brief Normalize a user-supplied "HH:MM-HH:MM" string to zero-padded form,
 *        or return "" if blank or invalid.
 */
String normalize_night_window(const String& text);

/**
 * @brief Return true if at least one weekday has a valid night window configured.
 */
bool has_any_night_hours(Configuration& cfg);

/**
 * @brief Check whether local time falls within the per-day night windows,
 *        including midnight spill-over from the previous day.
 */
bool is_in_night_hours(const struct tm& now_tm, Configuration& cfg);

/**
 * @brief Return (lazily creating) the global TZ mutex.
 */
SemaphoreHandle_t get_tz_mutex();

/**
 * @brief RAII guard serializing access to the global TZ environment variable.
 */
class ScopedTzLock {
    public:
        ScopedTzLock();
        ~ScopedTzLock();
        ScopedTzLock(const ScopedTzLock&) = delete;
        ScopedTzLock& operator=(const ScopedTzLock&) = delete;
    private:
        bool locked_;
};

/**
 * @brief Non-blocking wrapper around system local time via getLocalTime / time().
 *        Returns false if NTP time has not yet synced.
 */
bool get_current_local_time(struct tm& out_tm);

/**
 * @brief Validate a POSIX TZ string (blank = UTC0 is valid) and preview local time if synced.
 */
TzCheckResult validate_posix_tz(const String& tz, Configuration& cfg);

/**
 * @brief Apply POSIX TZ string (empty -> UTC0) and NTP servers.
 */
void apply_timezone(const String& tz);

/**
 * @brief Parse HTTP response body from Home Assistant JSON or plain text into PresenceState.
 */
PresenceState parse_presence_payload(const String& body, String& extracted_state);

/**
 * @brief Perform outbound HTTP/HTTPS GET to poll_url with optional Bearer token.
 *        Acquires NetworkManager mutex internally.
 */
PollResult poll_presence_url(const String& url, const String& token);

#endif // __ECO_SCHEDULER_H__
