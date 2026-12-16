#include "web_ui.h"

#include <ArduinoJson.h>
#include <Update.h>
#include <WiFi.h>
#include <cmath>

#include "config.h"
#include "eco_scheduler.h"
#include "power_manager.h"
#include "traffic.h"
#include "web_ui_html.h"

namespace {

portMUX_TYPE g_actions_mux = portMUX_INITIALIZER_UNLOCKED;
PendingControlActions g_pending_actions;

bool g_ota_started = false;
String g_ota_error;

bool starts_with_http_scheme(const String& url) {
    String lower = url;
    lower.toLowerCase();
    return lower.startsWith("http://") || lower.startsWith("https://");
}

// LAN clients are trusted; this only blocks cross-origin browser requests.
bool same_origin(WebServer& server) {
    String origin = server.header("Origin");
    if (origin.isEmpty()) {
        return true;
    }
    int scheme = origin.indexOf("://");
    String origin_host = (scheme >= 0) ? origin.substring(scheme + 3) : origin;
    return origin_host.equalsIgnoreCase(server.header("Host"));
}

void send_json(WebServer& server, int code, const JsonDocument& doc) {
    String payload;
    serializeJson(doc, payload);
    server.send(code, "application/json", payload);
}

void send_error_json(WebServer& server, int code, const String& detail) {
    JsonDocument doc;
    doc["ok"] = false;
    doc["detail"] = detail;
    send_json(server, code, doc);
}

void handle_get_status(WebServer& server) {
    Configuration& config = Configuration::getInstance();
    PowerManager& pm = PowerManager::getInstance();
    TraficManager& tm = TraficManager::getInstance();

    JsonDocument doc;
    doc["ok"] = true;
    doc["eco_mode"] = static_cast<int>(config.get_eco_mode());
    doc["active_eco_mode"] = static_cast<int>(config.get_active_eco_mode());
    doc["eco_state"] = static_cast<int>(config.get_eco_mode_state());
    doc["brightness"] = config.get_brightness();
    doc["lines_count"] = config.get_number_lines();
    doc["wifi_rssi"] = WiFi.RSSI();
    doc["ip"] = WiFi.localIP().toString();
    doc["hostname"] = "wlmonitor.local";
    doc["uptime_sec"] = static_cast<uint64_t>(millis() / 1000ULL);
    doc["free_heap"] = ESP.getFreeHeap();
    doc["cpu_mhz"] = getCpuFrequencyMhz();

    struct tm now_tm;
    bool time_synced = get_current_local_time(now_tm);
    doc["time_synced"] = time_synced;
    if (time_synced) {
        char buf[32];
        ScopedTzLock tz_lock;
        strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M %Z", &now_tm);
        doc["local_time"] = String(buf);
        doc["in_night_hours"] = is_in_night_hours(now_tm, config);
    } else {
        doc["local_time"] = "";
        doc["in_night_hours"] = false;
    }

    std::vector<Monitor> snapshot = tm.get_snapshot();
    JsonArray monitors_arr = doc["monitors"].to<JsonArray>();
    for (const auto& mon : snapshot) {
        JsonObject m_obj = monitors_arr.add<JsonObject>();
        m_obj["line"] = mon.line;
        m_obj["stop"] = mon.stop;
        m_obj["towards"] = mon.towards;
        m_obj["traffic_info"] = mon.traffic_info.GetFullString();
        m_obj["slot_cycling"] = mon.slot_cycling;

        JsonArray veh_arr = m_obj["vehicles"].to<JsonArray>();
        size_t limit = std::min<size_t>(mon.vehicles.size(), 4);
        for (size_t i = 0; i < limit; ++i) {
            const Vehicle& v = mon.vehicles[i];
            JsonObject v_obj = veh_arr.add<JsonObject>();
            v_obj["line"] = v.line;
            v_obj["towards"] = v.towards;
            v_obj["countdown"] = v.countdown;
            v_obj["is_barrier_free"] = v.is_barrier_free;
            v_obj["has_folding_ramp"] = v.has_folding_ramp;
            v_obj["is_airport"] = v.is_airport;
        }
    }

    send_json(server, 200, doc);
}

void handle_get_config(WebServer& server) {
    Configuration& config = Configuration::getInstance();

    JsonDocument doc;
    doc["ok"] = true;
    doc["rbl"] = config.get_rbl();
    doc["filter_rbl"] = config.get_rbl_filter();
    doc["eva"] = config.get_eva();
    doc["filter_eva"] = config.get_eva_filter();
    doc["lines_count"] = config.get_number_lines();
    doc["power_mode"] = static_cast<int>(config.get_eco_mode());
    doc["present_mode"] = static_cast<int>(config.get_present_eco_mode());
    doc["brightness"] = config.get_brightness();
    doc["tz"] = config.get_timezone();
    doc["poll_url"] = config.get_poll_url();
    doc["poll_token_set"] = !config.get_poll_token().isEmpty();
    doc["poll_interval"] = config.get_poll_interval_sec();

    JsonObject night = doc["night"].to<JsonObject>();
    for (int w = 0; w < NIGHT_DAY_COUNT; ++w) {
        night[String(w)] = config.get_night_hours(w);
    }

    send_json(server, 200, doc);
}

void handle_post_config(WebServer& server) {
    Configuration& config = Configuration::getInstance();

    if (!same_origin(server)) {
        send_error_json(server, 403, "Cross-origin request rejected");
        return;
    }
    if (!server.header("Content-Type").startsWith("application/json")) {
        send_error_json(server, 415, "Content-Type must be application/json");
        return;
    }

    JsonDocument req;
    String body = server.arg("plain");
    if (body.isEmpty()) {
        send_error_json(server, 400, "Empty JSON body");
        return;
    }
    DeserializationError err = deserializeJson(req, body);
    if (err) {
        send_error_json(server, 400, String("Invalid JSON: ") + err.c_str());
        return;
    }

    String new_rbl = req["rbl"] | config.get_rbl();
    String new_filter_rbl = req["filter_rbl"] | config.get_rbl_filter();
    String new_eva = req["eva"] | config.get_eva();
    String new_filter_eva = req["filter_eva"] | config.get_eva_filter();
    int32_t new_lines = req["lines_count"] | config.get_number_lines();
    int32_t new_power_mode = req["power_mode"] | static_cast<int32_t>(config.get_eco_mode());
    int32_t new_present_mode = req["present_mode"] | static_cast<int32_t>(config.get_present_eco_mode());
    String new_tz = req["tz"] | config.get_timezone();
    String new_poll_url = req["poll_url"] | config.get_poll_url();
    int32_t new_poll_interval = req["poll_interval"] | config.get_poll_interval_sec();
    String new_poll_token = req["poll_token"] | "";
    bool clear_poll_token = req["clear_poll_token"] | false;

    new_rbl.trim();
    new_filter_rbl.trim();
    new_eva.trim();
    new_filter_eva.trim();
    new_tz.trim();
    new_poll_url.trim();
    new_poll_token.trim();

    if (new_lines < LIMIT_MIN_NUMBER_LINES || new_lines > LIMIT_MAX_NUMBER_LINES) {
        send_error_json(server, 400, "lines_count must be between 1 and 3");
        return;
    }
    if (new_power_mode < NO_ECO || new_power_mode > ECO_HEAVY) {
        send_error_json(server, 400, "power_mode must be between 0 and 3");
        return;
    }
    if (new_present_mode < NO_ECO || new_present_mode > ECO_HEAVY) {
        send_error_json(server, 400, "present_mode must be between 0 and 3");
        return;
    }
    TzCheckResult tz_res = validate_posix_tz(new_tz, config);
    if (!tz_res.valid) {
        send_error_json(server, 400, tz_res.detail);
        return;
    }
    if (!new_poll_url.isEmpty() && !starts_with_http_scheme(new_poll_url)) {
        send_error_json(server, 400, "poll_url must start with http:// or https://");
        return;
    }
    if (new_poll_interval < 0 ||
        (new_poll_interval > 0 && new_poll_interval < MIN_POLL_INTERVAL_SEC) ||
        new_poll_interval > MAX_POLL_INTERVAL_SEC) {
        send_error_json(server, 400, "poll_interval must be 0 or 10..86400 seconds");
        return;
    }

    String new_nights[NIGHT_DAY_COUNT];
    JsonObjectConst night_obj = req["night"].as<JsonObjectConst>();
    for (int w = 0; w < NIGHT_DAY_COUNT; ++w) {
        String key(w);
        if (!night_obj.isNull() && night_obj[key].is<const char*>()) {
            String raw = night_obj[key].as<String>();
            raw.trim();
            if (!raw.isEmpty() && !parse_night_window(raw).valid) {
                send_error_json(server, 400, "Invalid night hours format (expected HH:MM-HH:MM)");
                return;
            }
            new_nights[w] = normalize_night_window(raw);
        } else {
            new_nights[w] = config.get_night_hours(w);
        }
    }

    bool tz_changed = (new_tz != config.get_timezone());
    bool wl_changed = (new_rbl != config.get_rbl() || new_filter_rbl != config.get_rbl_filter());
    bool oebb_changed = (new_eva != config.get_eva() || new_filter_eva != config.get_eva_filter());

    config.set_rbl(new_rbl);
    config.set_rbl_filter(new_filter_rbl);
    config.set_eva(new_eva);
    config.set_eva_filter(new_filter_eva);
    config.set_number_lines(new_lines);
    config.set_eco_mode(new_power_mode);
    config.set_present_eco_mode(new_present_mode);
    config.set_timezone(new_tz);
    for (int w = 0; w < NIGHT_DAY_COUNT; ++w) {
        config.set_night_hours(w, new_nights[w]);
    }
    config.set_poll_url(new_poll_url);
    config.set_poll_interval_sec(new_poll_interval);
    if (clear_poll_token) {
        config.set_poll_token("");
    } else if (!new_poll_token.isEmpty()) {
        config.set_poll_token(new_poll_token);
    }

    queue_reload_actions(tz_changed, wl_changed, oebb_changed);

    JsonDocument res;
    res["ok"] = true;
    res["detail"] = "Configuration saved" + String((tz_changed || wl_changed || oebb_changed) ? " and reloading." : ".");
    res["reload_tz"] = tz_changed;
    res["reload_wl"] = wl_changed;
    res["reload_oebb"] = oebb_changed;
    send_json(server, 200, res);
}

void handle_post_control(WebServer& server) {
    Configuration& config = Configuration::getInstance();
    PowerManager& pm = PowerManager::getInstance();

    if (!same_origin(server)) {
        send_error_json(server, 403, "Cross-origin request rejected");
        return;
    }
    if (!server.header("Content-Type").startsWith("application/json")) {
        send_error_json(server, 415, "Content-Type must be application/json");
        return;
    }

    JsonDocument req;
    String body = server.arg("plain");
    if (body.isEmpty() || deserializeJson(req, body)) {
        send_error_json(server, 400, "Invalid JSON control payload");
        return;
    }

    bool has_brightness = false;
    double br = 0.0;
    if (req["brightness"].is<double>() || req["brightness"].is<int>()) {
        br = req["brightness"].as<double>();
        if (!std::isfinite(br) || br < 5.0 || br > 100.0) {
            send_error_json(server, 400, "brightness must be 5..100");
            return;
        }
        has_brightness = true;
    }

    bool has_lines = false;
    int32_t lines = 0;
    if (req["lines_count"].is<int>()) {
        lines = req["lines_count"].as<int32_t>();
        if (lines < LIMIT_MIN_NUMBER_LINES || lines > LIMIT_MAX_NUMBER_LINES) {
            send_error_json(server, 400, "lines_count must be 1..3");
            return;
        }
        has_lines = true;
    }

    bool has_eco = false;
    PendingEcoRequest eco_req = PendingEcoRequest::None;
    EcoModeState eco_state = ECO_OFF;
    String eco_detail;
    if (req["eco"].is<const char*>()) {
        String eco = req["eco"].as<String>();
        eco.toLowerCase();
        if (eco == "off") {
            eco_req = PendingEcoRequest::Off;
            eco_state = ECO_OFF;
            eco_detail = "Waking display...";
        } else if (eco == "light") {
            eco_req = PendingEcoRequest::LightOn;
            eco_state = ECO_ON;
            eco_detail = "Entering ECO Light...";
        } else if (eco == "medium") {
            eco_req = PendingEcoRequest::MediumOn;
            eco_state = ECO_ON;
            eco_detail = "Entering ECO Medium...";
        } else if (eco == "heavy") {
            eco_req = PendingEcoRequest::HeavyOn;
            eco_state = ECO_ON;
            eco_detail = "Entering ECO Heavy...";
        } else {
            send_error_json(server, 400, "eco must be off, light, medium, or heavy");
            return;
        }
        has_eco = true;
    }

    const bool do_refresh = (req["refresh"] | false);
    const bool do_reboot = (req["reboot"] | false);

    if (!has_brightness && !has_lines && !has_eco && !do_refresh && !do_reboot) {
        send_error_json(server, 400, "No recognized control field");
        return;
    }

    String detail;
    if (has_brightness) {
        config.set_brightness(br);
        if (!pm.is_eco_active() && pm.is_dimming_enabled()) {
            pm.backlight_dim(br, 200);
        }
        detail = "Brightness updated.";
    }

    if (has_lines) {
        config.set_number_lines(lines);
        detail = "Layout updated.";
    }

    if (has_eco) {
        queue_eco_request(eco_req, eco_state);
        detail = eco_detail;
    }

    if (do_refresh) {
        queue_reload_actions(false, true, false);
        detail = "Refreshing departures...";
    }

    if (do_reboot) {
        queue_reboot_request();
        detail = "Rebooting...";
    }

    JsonDocument res;
    res["ok"] = true;
    res["detail"] = detail;
    send_json(server, 200, res);
}

void handle_poll_check(WebServer& server) {
    Configuration& config = Configuration::getInstance();
    String url = server.hasArg("url") ? server.arg("url") : config.get_poll_url();
    String token = server.hasArg("token") ? server.arg("token") : "";
    url.trim();
    token.trim();

    if (token.isEmpty() && url == config.get_poll_url()) {
        token = config.get_poll_token();
        token.trim();
    }

    if (url.isEmpty()) {
        JsonDocument doc;
        doc["ok"] = false;
        doc["http_code"] = 0;
        doc["state"] = "";
        doc["detail"] = "No polling URL provided";
        send_json(server, 400, doc);
        return;
    }

    PollResult res = poll_presence_url(url, token);
    JsonDocument doc;
    doc["ok"] = res.ok;
    doc["http_code"] = res.http_code;
    doc["state"] = res.state_text;
    doc["detail"] = res.detail;
    send_json(server, 200, doc);
}

void handle_tz_check(WebServer& server) {
    Configuration& config = Configuration::getInstance();
    String tz = server.hasArg("tz") ? server.arg("tz") : config.get_timezone();
    TzCheckResult res = validate_posix_tz(tz, config);

    JsonDocument doc;
    doc["ok"] = res.valid;
    doc["detail"] = res.detail;
    send_json(server, res.valid ? 200 : 400, doc);
}

void handle_ota_upload(WebServer& server) {
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
        g_ota_started = false;
        g_ota_error = "";
        if (!same_origin(server)) {
            g_ota_error = "Cross-origin request rejected";
            return;
        }
        if (getCpuFrequencyMhz() < 240) {
            PowerManager::getInstance().set_cpu_frequency(240);
        }
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            g_ota_error = Update.errorString();
        } else {
            g_ota_started = true;
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (g_ota_started && g_ota_error.isEmpty()) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                g_ota_error = Update.errorString();
                if (g_ota_error.isEmpty()) {
                    g_ota_error = "Flash write failed";
                }
                Update.abort();
            }
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (g_ota_started) {
            if (!g_ota_error.isEmpty()) {
                if (Update.isRunning()) {
                    Update.abort();
                }
            } else if (!Update.end(true)) {
                g_ota_error = Update.errorString();
                if (g_ota_error.isEmpty()) {
                    g_ota_error = "OTA finalization failed";
                }
                if (Update.isRunning()) {
                    Update.abort();
                }
            }
        }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        if (g_ota_started) {
            Update.abort();
            g_ota_started = false;
        }
        g_ota_error = "Upload aborted";
        if (PowerManager::getInstance().is_eco_active()) {
            PowerManager::getInstance().set_cpu_frequency(80);
        }
    }
}

void handle_ota_complete(WebServer& server) {
    if (!same_origin(server)) {
        send_error_json(server, 403, "Cross-origin request rejected");
        return;
    }
    server.sendHeader("Connection", "close");

    const bool ota_started = g_ota_started;
    const String ota_error = g_ota_error;
    g_ota_started = false;
    g_ota_error = "";

    if (!ota_started || !ota_error.isEmpty() || Update.hasError()) {
        String err = ota_error.isEmpty() ? String(Update.errorString()) : ota_error;
        if (err.isEmpty()) {
            err = "Firmware update failed";
        }
        if (PowerManager::getInstance().is_eco_active()) {
            PowerManager::getInstance().set_cpu_frequency(80);
        }
        send_error_json(server, 500, err);
        return;
    }

    JsonDocument res;
    res["ok"] = true;
    res["detail"] = "Firmware updated. Rebooting...";
    send_json(server, 200, res);
    queue_reboot_request();
}

} // namespace

void queue_eco_request(PendingEcoRequest req, EcoModeState state) {
    portENTER_CRITICAL(&g_actions_mux);
    g_pending_actions.eco = req;
    g_pending_actions.eco_state = state;
    portEXIT_CRITICAL(&g_actions_mux);
}

void queue_reload_actions(bool reload_tz, bool reload_wl, bool reload_oebb) {
    portENTER_CRITICAL(&g_actions_mux);
    g_pending_actions.reload_tz = g_pending_actions.reload_tz || reload_tz;
    g_pending_actions.reload_wl = g_pending_actions.reload_wl || reload_wl;
    g_pending_actions.reload_oebb = g_pending_actions.reload_oebb || reload_oebb;
    portEXIT_CRITICAL(&g_actions_mux);
}

void queue_reboot_request() {
    portENTER_CRITICAL(&g_actions_mux);
    g_pending_actions.reboot = true;
    portEXIT_CRITICAL(&g_actions_mux);
}

PendingControlActions take_pending_control_actions() {
    portENTER_CRITICAL(&g_actions_mux);
    PendingControlActions actions = g_pending_actions;
    g_pending_actions = PendingControlActions{};
    portEXIT_CRITICAL(&g_actions_mux);
    return actions;
}

void register_web_ui_routes(WebServer& server, bool include_full_ui) {
    static const char* kCollectedHeaders[] = {"Content-Type", "Origin", "Host"};
    server.collectHeaders(kCollectedHeaders, 3);

    if (include_full_ui) {
        server.on("/", HTTP_GET, [&server]() {
            server.send_P(200, "text/html; charset=utf-8", kWebUiHtml);
        });
        server.on("/api/status", HTTP_GET, [&server]() { handle_get_status(server); });
        server.on("/api/config", HTTP_GET, [&server]() { handle_get_config(server); });
        server.on("/api/config", HTTP_POST, [&server]() { handle_post_config(server); });
        server.on("/api/control", HTTP_POST, [&server]() { handle_post_control(server); });
        server.on(
            "/api/ota",
            HTTP_POST,
            [&server]() { handle_ota_complete(server); },
            [&server]() { handle_ota_upload(server); }
        );
    }

    server.on("/api/poll-check", HTTP_POST, [&server]() { handle_poll_check(server); });
    server.on("/api/poll-check", HTTP_GET, [&server]() { handle_poll_check(server); });

    server.on("/api/tz-check", HTTP_POST, [&server]() { handle_tz_check(server); });
    server.on("/api/tz-check", HTTP_GET, [&server]() { handle_tz_check(server); });

    server.on("/eco_heavy/on", HTTP_POST, [&server]() {
        if (!same_origin(server)) {
            send_error_json(server, 403, "Cross-origin request rejected");
            return;
        }
        queue_eco_request(PendingEcoRequest::HeavyOn);
        server.send(200, "application/json", "{\"status\":\"ok\",\"mode\":\"heavy\",\"active\":true}");
    });
    server.on("/eco_light/on", HTTP_POST, [&server]() {
        if (!same_origin(server)) {
            send_error_json(server, 403, "Cross-origin request rejected");
            return;
        }
        queue_eco_request(PendingEcoRequest::LightOn);
        server.send(200, "application/json", "{\"status\":\"ok\",\"mode\":\"light\",\"active\":true}");
    });
    server.on("/eco_light/off", HTTP_POST, [&server]() {
        if (!same_origin(server)) {
            send_error_json(server, 403, "Cross-origin request rejected");
            return;
        }
        queue_eco_request(PendingEcoRequest::Off);
        server.send(200, "application/json", "{\"status\":\"ok\",\"active\":false}");
    });
}
