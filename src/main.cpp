#include <ArduinoJson.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <limits>
#include <WiFiManager.h>

#include "colors.h"
#include "config.h"
#include "eco_scheduler.h"
#include "oebb.h"
#include "power_manager.h"
#include "resources.h"
#include "screen.h"
#include "traffic.h"
#include "user_button.h"
#include "web_ui.h"
#include "wiener_linien.h"

#define DEBUG
#undef DEBUG

/* Function Declarations */
void task_data_coordinator(void* pvParameters);
void task_screen_update(void* pvParameters);
void task_eco_supervisor(void* pvParameters);

void action_dim();
void action_eco_mode(unsigned long time_pressed);
void action_reset(unsigned long time_pressed);
void action_switch_layout();
void action_reconfigure();

constexpr uint32_t MANUAL_WAKE_TIMEOUT_MS = 120000;
portMUX_TYPE wake_override_mux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t wake_override_until_ms = 0;

bool wake_override_active() {
    portENTER_CRITICAL(&wake_override_mux);
    uint32_t until = wake_override_until_ms;
    portEXIT_CRITICAL(&wake_override_mux);
    return until != 0 && (int32_t)(until - (uint32_t)millis()) > 0;
}

void set_wake_override(bool enable) {
    uint32_t until = enable ? (uint32_t)millis() + MANUAL_WAKE_TIMEOUT_MS : 0;
    portENTER_CRITICAL(&wake_override_mux);
    wake_override_until_ms = until;
    portEXIT_CRITICAL(&wake_override_mux);
}

void activate_eco_mode();
void activate_eco_mode(EcoMode target_mode, EcoModeState target_state);
void deactivate_eco_mode(bool manual_wake = false);
void apply_auto_eco_level(EcoMode target);
void restore_auto_heavy_sleep();

/* Global Variables */
ButtonTaskConfig button_1_cfg;
ButtonTaskConfig button_2_cfg;

WLDeparture wl_departure = WLDeparture();
OEBBDeparture oebb_departure = OEBBDeparture();

/* Task Functions */

void task_data_coordinator(void* pvParameters) {
    TraficManager& traffic_manager = TraficManager::getInstance();
    Configuration& config = Configuration::getInstance();
    PowerManager& pm = PowerManager::getInstance();
    static std::vector<Monitor> combined_data;
    static std::vector<Monitor> wl_data;
    static std::vector<Monitor> oebb_data;
    static uint32_t no_data_counter = 0;

    combined_data.reserve(32);
    wl_data.reserve(16);
    oebb_data.reserve(16);

    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        // Notification of new data received -> clear old data
        combined_data.clear();

        // Fetch the latest data, only if RBL/EVA are configured
        if(config.get_rbl().length()) {
            wl_departure.get_latest_snapshot(wl_data);
            combined_data.insert(combined_data.end(), wl_data.begin(), wl_data.end());
        }
        if(config.get_eva().length()) {
            oebb_departure.get_latest_snapshot(oebb_data);
            combined_data.insert(combined_data.end(), oebb_data.begin(), oebb_data.end());
        }

        if (combined_data.size() > 0) {
            if(traffic_manager.acquire() == pdTRUE){
                if (no_data_counter){
                    if(no_data_counter >= 3 && !pm.is_eco_active()){
                        if (Screen::getInstance().acquire() == pdTRUE) {
                            pm.get_tft().fillScreen(COLOR_BG);
                            Screen::getInstance().release();
                        }
                        pm.backlight_on(config.get_brightness());
                    }
                    no_data_counter = 0;
                }
                traffic_manager.update(combined_data);
                traffic_manager.release();
            }
            Serial.printf("[Master] Combined Update: %d monitors total.\n", combined_data.size());
        } else {
            no_data_counter += 1;
            if(no_data_counter == 3){
                if(traffic_manager.acquire() == pdTRUE){
                    if (Screen::getInstance().acquire() == pdTRUE) {
                        pm.get_tft().fillScreen(COLOR_BG);
                        Screen::getInstance().release();
                    }
                    traffic_manager.update(combined_data);
                    traffic_manager.release();
                    if (!pm.is_eco_active()){
                        pm.backlight_on(15.0);
                    }
                }
            }
        }
    }
}

void task_screen_update(void* pvParameters) {
    PowerManager& instance = PowerManager::getInstance();
    TraficManager& traffic_manager = TraficManager::getInstance();
    Screen& screen = Screen::getInstance();
    while (true) {
        if(!instance.is_portal_active() && !instance.is_eco_active()) {
            // Only draw if the config portal is not active
            if(traffic_manager.acquire() == pdTRUE){
                if(screen.acquire() == pdTRUE){
                    traffic_manager.updateScreen();
                    screen.release();
                }
                traffic_manager.release();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(SCREEN_UPDATE_DELAY));
    }
}

void task_eco_supervisor(void* pvParameters) {
    Configuration& config = Configuration::getInstance();
    PowerManager& pm = PowerManager::getInstance();
    unsigned long last_eval_ms = 0;
    bool has_prev_in_night = false;
    bool prev_in_night = false;

    if (has_any_night_hours(config)) {
        struct tm init_tm;
        if (get_current_local_time(init_tm)) {
            has_prev_in_night = true;
            prev_in_night = is_in_night_hours(init_tm, config);
        }
    }

    while (true) {
        if (pm.is_portal_active()) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        pm.handle_http_client();

        PendingControlActions pending = take_pending_control_actions();
        if (pending.reboot) {
            vTaskDelay(pdMS_TO_TICKS(150));
            ESP.restart();
        }
        if (pending.reload_tz) {
            apply_timezone(config.get_timezone());
        }
        if (pending.reload_wl) {
            wl_departure.trigger_update();
        }
        if (pending.reload_oebb) {
            oebb_departure.reload();
        }
        if (pending.eco != PendingEcoRequest::None) {
            // Allow HTTP 200 response to flush before tearing down Wi-Fi in ECO_HEAVY.
            vTaskDelay(pdMS_TO_TICKS(100));
            if (pending.eco == PendingEcoRequest::HeavyOn) {
                activate_eco_mode(ECO_HEAVY, pending.eco_state);
            } else if (pending.eco == PendingEcoRequest::MediumOn) {
                activate_eco_mode(ECO_MEDIUM, pending.eco_state);
            } else if (pending.eco == PendingEcoRequest::LightOn) {
                activate_eco_mode(ECO_LIGHT, pending.eco_state);
            } else if (pending.eco == PendingEcoRequest::Off) {
                deactivate_eco_mode(true);
            }
            last_eval_ms = millis();
        }

        bool override_now = wake_override_active();
        static bool override_was_active = false;
        if (override_now) {
            override_was_active = true;
        } else if (override_was_active) {
            override_was_active = false;
            last_eval_ms = millis() - (static_cast<unsigned long>(MAX_POLL_INTERVAL_SEC) * 1000UL) - 1UL; // force immediate eval after timeout
        }

        String poll_url = config.get_poll_url();
        int32_t poll_sec = config.get_poll_interval_sec();
        bool polling_enabled = (!poll_url.isEmpty() && poll_sec > 0);
        bool night_enabled = has_any_night_hours(config);

        // If neither night hours nor polling is configured, ECO_HEAVY stays asleep
        // with zero periodic Wi-Fi wakeups (only button / active-WiFi HTTP endpoints wake it).
        if (!night_enabled && !polling_enabled) {
            has_prev_in_night = false;
            prev_in_night = false;
            last_eval_ms = millis();
            bool heavy_sleeping = pm.is_eco_active() && config.get_active_eco_mode() == ECO_HEAVY;
            vTaskDelay(pdMS_TO_TICKS(heavy_sleeping ? 1000 : 50));
            continue;
        }

        unsigned long eval_interval_ms = polling_enabled
            ? static_cast<unsigned long>(poll_sec) * 1000UL
            : 30000UL;

        unsigned long now_ms = millis();
        if (now_ms - last_eval_ms >= eval_interval_ms) {
            last_eval_ms = now_ms;

            if (pm.eco_acquire() == pdTRUE) {
                if (!override_now && !pm.is_portal_active()) {
                    struct tm now_tm;
                    bool has_time = night_enabled && get_current_local_time(now_tm);
                    bool in_night = has_time && is_in_night_hours(now_tm, config);
                    bool exited_night = has_prev_in_night && prev_in_night && !in_night;

                    if (!night_enabled) {
                        has_prev_in_night = false;
                        prev_in_night = false;
                    } else if (has_time) {
                        has_prev_in_night = true;
                        prev_in_night = in_night;
                    }

                    EcoModeState eco_state = config.get_eco_mode_state();
                    EcoMode active_mode = config.get_active_eco_mode();
                    EcoMode configured_mode = config.get_eco_mode();
                    String poll_token = config.get_poll_token();

                    if (eco_state == ECO_AUTOMATIC_ON) {
                        if (in_night) {
                            // Night hours always win: keep the configured sleep level.
                            // This also switches from a present level to the sleep level at night start.
                            apply_auto_eco_level(configured_mode);
                        } else if (polling_enabled) {
                            EcoMode present_mode = config.get_present_eco_mode();
                            if (active_mode == ECO_HEAVY) {
                                pm.set_cpu_frequency(240);
                                bool wifi_ok = pm.wifi_start();
                                if (!wifi_ok) {
                                    restore_auto_heavy_sleep();
                                } else {
                                    pm.eco_release();
                                    PollResult res = poll_presence_url(poll_url, poll_token);
                                    if (pm.eco_acquire() != pdTRUE) {
                                        continue;
                                    }
                                    if (!pm.is_portal_active() && config.get_eco_mode_state() == ECO_AUTOMATIC_ON) {
                                        if (res.ok) {
                                            if (res.presence == PresenceState::On) {
                                                apply_auto_eco_level(present_mode);
                                            } else if (res.presence == PresenceState::Off) {
                                                apply_auto_eco_level(configured_mode);
                                            }
                                        }
                                    }
                                    // Undo the temporary 240 MHz/Wi-Fi wake if HEAVY is still the active level
                                    // (e.g. presence Off, Unknown, or failed poll). No-op for other targets.
                                    restore_auto_heavy_sleep();
                                }
                            } else {
                                pm.eco_release();
                                PollResult res = poll_presence_url(poll_url, poll_token);
                                if (pm.eco_acquire() != pdTRUE) {
                                    continue;
                                }
                                if (res.ok && !pm.is_portal_active() &&
                                    config.get_eco_mode_state() == ECO_AUTOMATIC_ON) {
                                    if (res.presence == PresenceState::On) {
                                        apply_auto_eco_level(present_mode);
                                    } else if (res.presence == PresenceState::Off) {
                                        apply_auto_eco_level(configured_mode);
                                    }
                                }
                            }
                        } else if (night_enabled && exited_night) {
                            // Night-hours only (no presence URL): wake automatically only on night window exit (true -> false).
                            deactivate_eco_mode();
                        }
                    } else if (eco_state == ECO_OFF) {
                        if (in_night && configured_mode != NO_ECO) {
                            activate_eco_mode(configured_mode, ECO_AUTOMATIC_ON);
                        } else if (!in_night && polling_enabled &&
                                   (configured_mode != NO_ECO || config.get_present_eco_mode() != NO_ECO)) {
                            EcoMode present_mode = config.get_present_eco_mode();
                            pm.eco_release();
                            PollResult res = poll_presence_url(poll_url, poll_token);
                            if (pm.eco_acquire() != pdTRUE) {
                                continue;
                            }
                            if (res.ok && !pm.is_portal_active() && config.get_eco_mode_state() == ECO_OFF) {
                                if (res.presence == PresenceState::Off) {
                                    EcoMode latest_mode = config.get_eco_mode();
                                    if (latest_mode != NO_ECO) {
                                        activate_eco_mode(latest_mode, ECO_AUTOMATIC_ON);
                                    }
                                } else if (res.presence == PresenceState::On && present_mode != NO_ECO) {
                                    apply_auto_eco_level(present_mode);
                                }
                            }
                        }
                    }
                }
                pm.eco_release();
            }
        }

        // Sleep longer when Wi-Fi is off in ECO_HEAVY to minimize idle wakeups.
        bool heavy_sleeping = pm.is_eco_active() && config.get_active_eco_mode() == ECO_HEAVY;
        vTaskDelay(pdMS_TO_TICKS(heavy_sleeping ? 1000 : 50));
    }
}

/* Button Action Callbacks */

void action_reset(unsigned long time_pressed){
    Configuration& config = Configuration::getInstance();
    WiFiManager wifi_manager;
    if (SOFT_RESET_TIME <= time_pressed && time_pressed < HARD_RESET_TIME) {
        wifi_manager.resetSettings();
        ESP.restart();
    } else if (time_pressed >= HARD_RESET_TIME){
        config.clear();
        wifi_manager.resetSettings();
        ESP.restart();
    }
}

void action_dim(){
    PowerManager& pm = PowerManager::getInstance();
    Configuration& config = Configuration::getInstance();
    if (pm.is_eco_active()) {
        deactivate_eco_mode(true);
        return;
    }
    double brightness = config.get_brightness();
    if (brightness > 75.0) {
        brightness = 75.0;
    } else if (brightness > 50.0) {
        brightness = 50.0;
    } else if (brightness > 25.0) {
        brightness = 25.0;
    } else {
        brightness = 100.0;
    }
    config.set_brightness(brightness);
    if (!pm.is_eco_active()) {
        pm.backlight_dim(brightness, 300);
    }
}

void action_eco_mode(unsigned long time_pressed){
    PowerManager& pm = PowerManager::getInstance();
    Configuration& config = Configuration::getInstance();
    if (time_pressed >= 1000) {
        if(pm.eco_acquire() == pdTRUE){
            switch (config.get_eco_mode_state())
            {
                case ECO_OFF:
                    if (wake_override_active()) {
                        set_wake_override(true);
                    } else {
                        activate_eco_mode();
                    }
                    break;
                case ECO_ON:
                case ECO_AUTOMATIC_ON:
                    deactivate_eco_mode(true);
                    break;
                default:
                    break;
            }
            pm.eco_release();
        }
    }
}

void action_switch_layout(){
    Configuration& config = Configuration::getInstance();
    int num_lines = config.get_number_lines();
    if (num_lines == LIMIT_MAX_NUMBER_LINES) {
        config.set_number_lines(LIMIT_MIN_NUMBER_LINES);
    } else {
        config.set_number_lines(num_lines + 1);
    }
}

void action_reconfigure(){
    PowerManager& pm = PowerManager::getInstance();
    if(!pm.is_portal_active()){
        pm.notify_reconfiguration();
    } else{
        pm.deactivate_portal();
    }
}

void action_unused(){
    PowerManager& pm = PowerManager::getInstance();
    if (pm.is_eco_active()) {
        deactivate_eco_mode(true);
    }
}

/* Eco Mode State Transitions Functions */

void activate_eco_mode() {
    Configuration& config = Configuration::getInstance();
    activate_eco_mode(config.get_eco_mode(), ECO_ON);
}

void activate_eco_mode(EcoMode target_mode, EcoModeState target_state) {
    PowerManager& pm = PowerManager::getInstance();
    Configuration& config = Configuration::getInstance();
    if (pm.eco_acquire() != pdTRUE) {
        return;
    }

    if (target_mode == NO_ECO) {
        pm.eco_release();
        return;
    }

    set_wake_override(false);

    // Mark ECO active before closing OEBB / fading display so background tasks
    // observe is_eco_active() == true immediately.
    config.set_eco_mode_state(target_state);
    if ((target_mode == ECO_HEAVY || target_mode == ECO_MEDIUM) && config.get_eva().length() > 0) {
        oebb_departure.close();
    }
    pm.eco_mode_on(target_mode);

    pm.eco_release();
}

void deactivate_eco_mode(bool manual_wake) {
    PowerManager& pm = PowerManager::getInstance();
    Configuration& config = Configuration::getInstance();
    if (pm.eco_acquire() != pdTRUE) {
        return;
    }

    if (config.get_brightness() <= 0.0) {
        config.set_brightness(100.0);
    }
    EcoMode prev_active = config.get_active_eco_mode();
    pm.eco_mode_off();
    config.set_eco_mode_state(ECO_OFF);
    wl_departure.trigger_update();

    if (config.get_eva().length() > 0 && !oebb_departure.is_connected()) {
        if (prev_active == ECO_HEAVY || prev_active == ECO_MEDIUM) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        oebb_departure.setup();
    }

    pm.eco_release();
    if (manual_wake) {
        set_wake_override(true);
    }
}

void apply_auto_eco_level(EcoMode target) {
    Configuration& config = Configuration::getInstance();
    EcoModeState state = config.get_eco_mode_state();
    EcoMode active = config.get_active_eco_mode();
    if (target == NO_ECO) {
        if (state != ECO_OFF) deactivate_eco_mode();
        return;
    }
    if (state == ECO_AUTOMATIC_ON && active == target) return;
    if (state == ECO_OFF) {
        activate_eco_mode(target, ECO_AUTOMATIC_ON);
        return;
    }
    // Level change while automatic: full wake then enter target to restore Wi-Fi/ÖBB correctly.
    deactivate_eco_mode();
    activate_eco_mode(target, ECO_AUTOMATIC_ON);
}

void restore_auto_heavy_sleep() {
    Configuration& config = Configuration::getInstance();
    PowerManager& pm = PowerManager::getInstance();
    if (!pm.is_portal_active() &&
        config.get_eco_mode_state() == ECO_AUTOMATIC_ON &&
        config.get_active_eco_mode() == ECO_HEAVY) {
        pm.wifi_stop();
        pm.set_cpu_frequency(80);
    }
}

/**
 * @brief Setup function for initializing the application.
 */
void setup() {

    // Loading the config
    Configuration& config = Configuration::getInstance();
    config.load();
    set_wake_override(true);
    if (config.get_eco_mode_state() != ECO_OFF) {
        config.set_eco_mode_state(ECO_OFF);
    }
    // Create the PowerManager + TrafficManager Instance
    PowerManager& pm = PowerManager::getInstance();
    TraficManager& tm = TraficManager::getInstance();
    // Initialize Serial communication
    Serial.begin(115200);
    get_tz_mutex();

    // Check if PSRAM is available
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    if(!(chip_info.features & CHIP_FEATURE_EMB_PSRAM)) {
        Serial.println(F("No embedded PSRAM available."));
    }
    uint32_t psram_size = ESP.getPsramSize();
    if(psram_size > 0){
        Serial.printf("PSRAM detected, total size: %d bytes\n", psram_size);
        if (!esp_spiram_is_initialized()) {
            Serial.println(F("PSRAM not initialised!"));
        }
    }

    Serial.println(F("Turning Bluetooth OFF..."));
    pm.bluetooth_stop();

    Serial.println(F("Init TFT..."));
    double brightness = config.get_brightness();
    // Start the screen with the specified brightness
    pm.begin(brightness);

    // Create a task for reading the reset button state
    uint8_t screen_rotation = pm.get_tft().getRotation();
    Serial.println(F("Init reset actions..."));
    button_2_cfg.config = &config;
    button_2_cfg.isr = &handle_button_2_interrupt;
    button_2_cfg.interrupt_handler_short = (screen_rotation == 1) ? &action_unused : &action_dim;
    button_2_cfg.interrupt_handler_long = (screen_rotation == 1) ? &action_reset : &action_eco_mode;
    button_2_cfg.interrupt_handler_double = (screen_rotation == 1) ? &action_reconfigure : &action_switch_layout;
    button_2_cfg.pin = GPIO_NUM_0;
    button_2_cfg.semaphore = xSemaphoreCreateBinary();
    BaseType_t status = xTaskCreatePinnedToCore(
        Button::action,
        "task_btn_1",
        (screen_rotation == 1) ? 1024 * 8 : 1024 * 16,
        static_cast<void*>(&button_2_cfg),
        1,
        NULL,
        PRO_CPU_NUM
    );
    if(status != pdTRUE){
        Serial.printf("Could not create button 2 task: %d\n", status);
    }

    // Register custom HTTP routes for both WiFiManager portal and runtime WebServer.
    pm.register_http_routes(register_web_ui_routes);

    // Enter Power Manager Setup (Configure WiFi, RBL, EVA, ECO, etc.)
    pm.setup();

    // Sync with a time server using configured POSIX timezone
    bool restore_eco = (config.get_eco_mode_state() != ECO_OFF);
    TFT_eSPI& tft = pm.get_tft();
    tft.setCursor(0, 0, INSTRUCTION_FONT_SIZE);
    tft.setTextColor(COLOR_TEXT_YELLOW, COLOR_BG);
    if (!restore_eco) {
        tft.println(F("\n\n\nTime Synchronisation..."));
    }
    apply_timezone(config.get_timezone());
    Serial.println(F("Waiting for NTP time sync..."));
    struct tm timeinfo;
    if (!getLocalTime(&timeinfo)) {
        Serial.println(F("Failed to obtain time"));
    } else {
        Serial.println(F("Time synchronized!"));
    }

    // Check if WiFi is successfully connected
    if (WiFi.status() != WL_CONNECTED) {
        pm.backlight_on(config.get_brightness());
        tft.fillScreen(COLOR_BG);
        tft.setCursor(0, 0, INSTRUCTION_FONT_SIZE);
        tft.setTextColor(COLOR_TEXT_YELLOW, COLOR_BG);
        tft.println("\n\n\nFailed to connect to WiFi...");
        delay(ERROR_RESET_DELAY);
        ESP.restart();
    }
    // Create tasks for data updating and screen updating before applying initial ECO mode
    // so task_screen exists when ECO_MEDIUM / ECO_HEAVY calls task_suspend().
    TaskHandle_t data_coordinator = nullptr;
    status = xTaskCreatePinnedToCore(task_data_coordinator, "task_data_update", 1024 * 16, NULL, 2, &data_coordinator, APP_CPU_NUM);
    if (status == pdPASS) {
        wl_departure.set_notification(data_coordinator);
        oebb_departure.set_notification(data_coordinator);
    } else {
        Serial.printf("Could not create data coordinator task: %d\n", status);
    }
    pm.draw();

    if (restore_eco) {
        pm.eco_mode_on(config.get_active_eco_mode());
    }
    if (!pm.is_eco_active() || config.get_active_eco_mode() != ECO_HEAVY) {
        pm.start_http_server();
    }
    // Setup is finished, setup WienerLinien Timer
    wl_departure.setup();
    // Requires Internet to fetch station ID
    if(!pm.is_eco_active()){
        oebb_departure.setup();
    }

    // Configure User Buttons
    button_1_cfg.config = &config;
    button_1_cfg.isr = &handle_button_1_interrupt;
    button_1_cfg.interrupt_handler_short = (screen_rotation == 1) ? &action_dim : &action_unused;
    button_1_cfg.interrupt_handler_long = (screen_rotation == 1) ? &action_eco_mode : &action_reset;
    button_1_cfg.interrupt_handler_double = (screen_rotation == 1) ? &action_switch_layout : &action_reconfigure;
    button_1_cfg.pin = GPIO_NUM_14;
    button_1_cfg.semaphore = xSemaphoreCreateBinary();
    status = xTaskCreatePinnedToCore(
        Button::action,
        "task_btn_2",
        (screen_rotation == 1) ? 1024 * 16 : 1024 * 8,
        static_cast<void*>(&button_1_cfg),
        1,
        NULL,
        PRO_CPU_NUM
    );
    if(status != pdTRUE){
        Serial.printf("Could not create button 1 task: %d\n", status);
    }

    // Start HTTP request handler + periodic night-hours/presence ECO supervisor
    status = xTaskCreatePinnedToCore(
        task_eco_supervisor,
        "task_eco_supervisor",
        1024 * 12,
        NULL,
        1,
        NULL,
        PRO_CPU_NUM
    );
    if (status != pdTRUE) {
        Serial.printf("Could not create eco supervisor task: %d\n", status);
    }
}

/**
 * @brief Main loop function (not actively used in this application).
 */
void loop() {
  // This loop is intentionally left empty since the application is task-based.
}
