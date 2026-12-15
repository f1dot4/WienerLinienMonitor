#include "eco_scheduler.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "network_manager.h"

namespace {

SemaphoreHandle_t g_tz_mutex = nullptr;

} // namespace

SemaphoreHandle_t get_tz_mutex() {
    if (g_tz_mutex == nullptr) {
        g_tz_mutex = xSemaphoreCreateMutex();
    }
    return g_tz_mutex;
}

ScopedTzLock::ScopedTzLock() : locked_(false) {
    SemaphoreHandle_t mtx = get_tz_mutex();
    if (mtx && xSemaphoreTake(mtx, portMAX_DELAY) == pdTRUE) {
        locked_ = true;
    }
}

ScopedTzLock::~ScopedTzLock() {
    if (locked_ && g_tz_mutex != nullptr) {
        xSemaphoreGive(g_tz_mutex);
    }
}

namespace {

bool parse_hhmm(const String& part, int& out_minutes) {
    String trimmed = part;
    trimmed.trim();
    int colon = trimmed.indexOf(':');
    if (colon <= 0 || colon >= static_cast<int>(trimmed.length()) - 1) {
        return false;
    }
    String hour_str = trimmed.substring(0, colon);
    String min_str = trimmed.substring(colon + 1);
    if (hour_str.length() > 2 || min_str.length() != 2) {
        return false;
    }
    for (size_t i = 0; i < hour_str.length(); i++) {
        if (!isDigit(hour_str[i])) return false;
    }
    for (size_t i = 0; i < min_str.length(); i++) {
        if (!isDigit(min_str[i])) return false;
    }
    int hour = hour_str.toInt();
    int minute = min_str.toInt();
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return false;
    }
    out_minutes = hour * 60 + minute;
    return true;
}

String format_hhmm(int total_minutes) {
    char buf[6];
    snprintf(buf, sizeof(buf), "%02d:%02d", total_minutes / 60, total_minutes % 60);
    return String(buf);
}

bool starts_with_ignore_case(const String& text, const char* prefix) {
    String lower = text;
    lower.toLowerCase();
    return lower.startsWith(prefix);
}

bool parse_uint_range(const String& s, size_t& pos, int min_val, int max_val, int max_digits) {
    size_t start = pos;
    int val = 0;
    int digits = 0;
    while (pos < s.length() && isDigit(s[pos]) && digits < max_digits) {
        val = val * 10 + (s[pos] - '0');
        pos++;
        digits++;
    }
    if (pos == start) {
        return false;
    }
    // Reject extra trailing digits beyond max_digits
    if (pos < s.length() && isDigit(s[pos])) {
        return false;
    }
    return val >= min_val && val <= max_val;
}

bool parse_tz_name(const String& s, size_t& pos) {
    if (pos >= s.length()) {
        return false;
    }
    if (s[pos] == '<') {
        pos++;
        size_t start = pos;
        while (pos < s.length() && s[pos] != '>') {
            char c = s[pos];
            if (!isAlphaNumeric(c) && c != '+' && c != '-') {
                return false;
            }
            pos++;
        }
        if (pos == start || (pos - start) < 3 || pos >= s.length() || s[pos] != '>') {
            return false;
        }
        pos++;
        return true;
    }
    size_t start = pos;
    while (pos < s.length() && isAlpha(s[pos])) {
        pos++;
    }
    return (pos - start) >= 3;
}

bool parse_tz_offset(const String& s, size_t& pos, int max_hours) {
    if (pos >= s.length()) {
        return false;
    }
    if (s[pos] == '+' || s[pos] == '-') {
        pos++;
    }
    if (!parse_uint_range(s, pos, 0, max_hours, 3)) {
        return false;
    }
    if (pos < s.length() && s[pos] == ':') {
        pos++;
        if (!parse_uint_range(s, pos, 0, 59, 2)) {
            return false;
        }
        if (pos < s.length() && s[pos] == ':') {
            pos++;
            if (!parse_uint_range(s, pos, 0, 59, 2)) {
                return false;
            }
        }
    }
    return true;
}

bool parse_tz_rule(const String& s, size_t& pos) {
    if (pos >= s.length()) {
        return false;
    }
    if (s[pos] == 'J') {
        pos++;
        if (!parse_uint_range(s, pos, 1, 365, 3)) {
            return false;
        }
    } else if (s[pos] == 'M') {
        pos++;
        if (!parse_uint_range(s, pos, 1, 12, 2)) return false;
        if (pos >= s.length() || s[pos] != '.') return false;
        pos++;
        if (!parse_uint_range(s, pos, 1, 5, 1)) return false;
        if (pos >= s.length() || s[pos] != '.') return false;
        pos++;
        if (!parse_uint_range(s, pos, 0, 6, 1)) return false;
    } else if (isDigit(s[pos])) {
        if (!parse_uint_range(s, pos, 0, 365, 3)) {
            return false;
        }
    } else {
        return false;
    }

    if (pos < s.length() && s[pos] == '/') {
        pos++;
        if (!parse_tz_offset(s, pos, 167)) {
            return false;
        }
    }
    return true;
}

bool is_valid_posix_tz_grammar(const String& tz) {
    if (tz.isEmpty()) {
        return true;
    }
    size_t pos = 0;
    if (!parse_tz_name(tz, pos)) {
        return false;
    }
    if (!parse_tz_offset(tz, pos, 24)) {
        return false;
    }
    if (pos == tz.length()) {
        return true;
    }
    // Optional DST zone name
    if (!parse_tz_name(tz, pos)) {
        return false;
    }
    // Optional DST offset (present when not ',' and not end)
    if (pos < tz.length() && tz[pos] != ',') {
        if (!parse_tz_offset(tz, pos, 24)) {
            return false;
        }
    }
    if (pos == tz.length()) {
        return true;
    }
    // Optional ,start,end DST transition rules
    if (tz[pos] != ',') {
        return false;
    }
    pos++;
    if (!parse_tz_rule(tz, pos)) {
        return false;
    }
    if (pos >= tz.length() || tz[pos] != ',') {
        return false;
    }
    pos++;
    if (!parse_tz_rule(tz, pos)) {
        return false;
    }
    return pos == tz.length();
}

} // namespace

NightWindow parse_night_window(const String& text) {
    NightWindow result{false, 0, 0};
    String trimmed = text;
    trimmed.trim();
    if (trimmed.isEmpty()) {
        return result;
    }
    int dash = trimmed.indexOf('-');
    if (dash <= 0 || dash >= static_cast<int>(trimmed.length()) - 1) {
        return result;
    }
    if (trimmed.indexOf('-', dash + 1) != -1) {
        return result;
    }
    int start_min = 0;
    int end_min = 0;
    if (!parse_hhmm(trimmed.substring(0, dash), start_min) ||
        !parse_hhmm(trimmed.substring(dash + 1), end_min)) {
        return result;
    }
    if (start_min == end_min) {
        return result;
    }
    result.valid = true;
    result.start_minutes = start_min;
    result.end_minutes = end_min;
    return result;
}

String normalize_night_window(const String& text) {
    NightWindow win = parse_night_window(text);
    if (!win.valid) {
        return "";
    }
    return format_hhmm(win.start_minutes) + "-" + format_hhmm(win.end_minutes);
}

bool has_any_night_hours(Configuration& cfg) {
    for (int wday = 0; wday < NIGHT_DAY_COUNT; wday++) {
        if (parse_night_window(cfg.get_night_hours(wday)).valid) {
            return true;
        }
    }
    return false;
}

bool is_in_night_hours(const struct tm& now_tm, Configuration& cfg) {
    if (now_tm.tm_wday < 0 || now_tm.tm_wday >= NIGHT_DAY_COUNT) {
        return false;
    }
    int now_min = now_tm.tm_hour * 60 + now_tm.tm_min;

    NightWindow today = parse_night_window(cfg.get_night_hours(now_tm.tm_wday));
    if (today.valid) {
        if (today.start_minutes < today.end_minutes) {
            if (now_min >= today.start_minutes && now_min < today.end_minutes) {
                return true;
            }
        } else {
            // Spill-over window starts on today's evening (e.g. 23:00-06:00).
            if (now_min >= today.start_minutes) {
                return true;
            }
        }
    }

    int prev_wday = (now_tm.tm_wday + NIGHT_DAY_COUNT - 1) % NIGHT_DAY_COUNT;
    NightWindow yesterday = parse_night_window(cfg.get_night_hours(prev_wday));
    if (yesterday.valid && yesterday.start_minutes > yesterday.end_minutes) {
        // Early-morning tail of yesterday's spill-over window.
        if (now_min < yesterday.end_minutes) {
            return true;
        }
    }

    return false;
}

bool get_current_local_time(struct tm& out_tm) {
    time_t now = time(nullptr);
    // Reject unsynced epoch times (before 2021-01-01) without blocking 5s in getLocalTime().
    if (now < 1609459200) {
        return false;
    }
    SemaphoreHandle_t mtx = get_tz_mutex();
    if (mtx && xSemaphoreTake(mtx, portMAX_DELAY) == pdTRUE) {
        bool ok = getLocalTime(&out_tm, 0);
        xSemaphoreGive(mtx);
        return ok;
    }
    return getLocalTime(&out_tm, 0);
}

TzCheckResult validate_posix_tz(const String& tz, Configuration& cfg) {
    (void)cfg;
    String trimmed = tz;
    trimmed.trim();

    if (!is_valid_posix_tz_grammar(trimmed)) {
        return TzCheckResult{
            false,
            "Invalid POSIX TZ (expected e.g. UTC0 or CET-1CEST,M3.5.0,M10.5.0/3)"
        };
    }

    String test_tz = trimmed.isEmpty() ? String("UTC0") : trimmed;
    String time_preview = "NTP not synced yet";

    {
        ScopedTzLock tz_lock;

        const char* prev_tz_env = getenv("TZ");
        char* saved_tz = (prev_tz_env != nullptr) ? strdup(prev_tz_env) : nullptr;

        setenv("TZ", test_tz.c_str(), 1);
        tzset();

        time_t now = time(nullptr);
        if (now >= 1609459200) {
            struct tm tm_preview;
            if (localtime_r(&now, &tm_preview) != nullptr) {
                char buf[32];
                strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &tm_preview);
                time_preview = String(buf);
            }
        }

        if (saved_tz != nullptr) {
            setenv("TZ", saved_tz, 1);
            free(saved_tz);
        } else {
            unsetenv("TZ");
        }
        tzset();
    }

    if (trimmed.isEmpty()) {
        return TzCheckResult{true, "Valid (blank = UTC0) -> " + time_preview};
    }
    return TzCheckResult{true, "Valid POSIX TZ -> " + time_preview};
}

void apply_timezone(const String& tz) {
    String effective_tz = tz;
    effective_tz.trim();
    if (effective_tz.isEmpty()) {
        effective_tz = "UTC0";
    }
    SemaphoreHandle_t mtx = get_tz_mutex();
    if (mtx) xSemaphoreTake(mtx, portMAX_DELAY);
    configTzTime(effective_tz.c_str(), "pool.ntp.org", "time.nist.gov");
    if (mtx) xSemaphoreGive(mtx);
}

PresenceState parse_presence_payload(const String& body, String& extracted_state) {
    String trimmed = body;
    trimmed.trim();
    extracted_state = "";

    if (trimmed.isEmpty()) {
        return PresenceState::Unknown;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, trimmed);
    if (!err && doc.is<JsonObject>() && !doc["state"].isNull()) {
        extracted_state = doc["state"].as<String>();
    } else {
        extracted_state = trimmed;
        if (extracted_state.length() >= 2 &&
            extracted_state.startsWith("\"") &&
            extracted_state.endsWith("\"")) {
            extracted_state = extracted_state.substring(1, extracted_state.length() - 1);
        }
    }

    extracted_state.trim();
    extracted_state.toLowerCase();

    if (extracted_state == "on") {
        return PresenceState::On;
    }
    if (extracted_state == "off") {
        return PresenceState::Off;
    }
    return PresenceState::Unknown;
}

PollResult poll_presence_url(const String& url, const String& token) {
    PollResult result{false, 0, PresenceState::Unknown, "", ""};
    String trimmed_url = url;
    trimmed_url.trim();

    if (trimmed_url.isEmpty()) {
        result.detail = "No polling URL configured";
        return result;
    }

    bool is_https = starts_with_ignore_case(trimmed_url, "https://");
    bool is_http = starts_with_ignore_case(trimmed_url, "http://");
    if (!is_https && !is_http) {
        result.detail = "URL must start with http:// or https://";
        return result;
    }

    if (WiFi.status() != WL_CONNECTED) {
        result.detail = "Wi-Fi is not connected";
        return result;
    }

    NetworkManager& network = NetworkManager::getInstance();
    if (network.acquire() != pdTRUE) {
        result.detail = "Failed to acquire network lock";
        return result;
    }

    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(5000);

    bool begun = false;
    WiFiClient plain_client;
    WiFiClientSecure secure_client;
    if (is_https) {
        secure_client.setInsecure();
        begun = http.begin(secure_client, trimmed_url);
    } else {
        begun = http.begin(plain_client, trimmed_url);
    }

    if (!begun) {
        network.release();
        result.detail = "Failed to initialize HTTP client";
        return result;
    }

    String trimmed_token = token;
    trimmed_token.trim();
    if (!trimmed_token.isEmpty()) {
        http.addHeader("Authorization", "Bearer " + trimmed_token);
    }

    result.http_code = http.GET();
    if (result.http_code > 0) {
        String body = http.getString();
        result.presence = parse_presence_payload(body, result.state_text);
        if (result.http_code >= 200 && result.http_code < 300) {
            result.ok = true;
            if (result.presence == PresenceState::On) {
                result.detail = "HTTP " + String(result.http_code) + " -> state: on";
            } else if (result.presence == PresenceState::Off) {
                result.detail = "HTTP " + String(result.http_code) + " -> state: off";
            } else {
                String preview = result.state_text;
                if (preview.length() > 60) {
                    preview = preview.substring(0, 60) + "...";
                }
                result.detail = "HTTP " + String(result.http_code) + " -> unexpected state: " + preview;
            }
        } else {
            result.detail = "HTTP error " + String(result.http_code);
        }
    } else {
        result.detail = "Request failed: " + http.errorToString(result.http_code);
    }

    http.end();
    network.release();
    return result;
}
