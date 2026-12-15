#ifndef __POWER_MANAGER_H__
#define __POWER_MANAGER_H__

#include <functional>
#include <memory>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <TFT_eSPI.h>  // by Bodmer 2.5.43, user config 206

#include "config.h"

#define DEFAULT_DURATION 300
#define DEFAULT_PWM_FREQUENCY 5000
#define DEFAULT_PWM_RESOLUTION 8
#define DEFAULT_MAX_LEVEL 255 // 2^DEFAULT_PWM_RESOLUTION - 1

#define PARAM_ID_ECO "power_mode"
#define PARAM_ID_RBL "rbl"
#define PARAM_ID_FILTER_RBL "filter_rbl"
#define PARAM_ID_EVA "eva"
#define PARAM_ID_FILTER_EVA "filter_eva"
#define PARAM_ID_COUNT "lines_count"
#define PARAM_ID_TZ "tz"
#define PARAM_ID_NIGHT_PREFIX "night_"
#define PARAM_ID_POLL_URL "poll_url"
#define PARAM_ID_POLL_TOKEN "poll_token"
#define PARAM_ID_POLL_INTERVAL "poll_interval"

extern void task_screen_update(void* pvParameters);
class PowerManager {
    private:
        WiFiManager wifi_manager;
        std::unique_ptr<WebServer> http_server;
        SemaphoreHandle_t http_mutex;
        SemaphoreHandle_t eco_mutex;
        std::function<void(WebServer&, bool)> http_route_registrar;
        TFT_eSPI _tft = TFT_eSPI();
        TaskHandle_t task_screen;
        TaskHandle_t task_reconfigure;
        int bl_pwm_channel;
        bool use_bl_pwm;
        volatile bool _is_portal_active;
        volatile bool _is_portal_session;

        void backlight_fade_in(int target_level = DEFAULT_MAX_LEVEL, int duration = DEFAULT_DURATION);

        void backlight_fade_out(int target_level = 0, int duration = DEFAULT_DURATION);

        void configure_wifi_manager();

        void refresh_wifi_manager_parameters();

        void save_wfi_manager_parameters(WiFiManager& wifi_manager);

        explicit PowerManager();

        void setup_backlight_pwm();

        static void task_config_portal(void *pvParameters);

    public:

        static PowerManager& getInstance();

        // Delete copy constructor and assignment operator
        PowerManager(const PowerManager&) = delete;
        void operator=(const PowerManager&) = delete;

        TFT_eSPI& get_tft(){
            return _tft;
        }

        void setup();

        void register_http_routes(std::function<void(WebServer&, bool)> registrar);

        void start_http_server();

        void stop_http_server();

        void handle_http_client();

        BaseType_t screen_acquire();

        void screen_release();

        BaseType_t network_acquire();

        void network_release();

        BaseType_t eco_acquire();

        void eco_release();

        void reconfigure();

        bool is_portal_active();

        void deactivate_portal();

        void begin(double brightness = 100.0);

        void draw();

        double get_brightness();

        bool is_dimming_enabled();

        void backlight_dim(double brightness, int duration);

        bool is_backlight_on();

        void backlight_on(double brightness = 100.0);

        void backlight_off(double brightness = 0.0);

        void display_off();

        void display_on();

        void set_cpu_frequency(int f);

        void bluetooth_start();

        void bluetooth_stop();

        bool wifi_start();

        void wifi_stop();

        void notify_reconfiguration();

        void task_suspend();

        void task_resume();

        bool is_eco_active();

        void eco_mode_on();

        void eco_mode_on(EcoMode mode);

        void eco_mode_off();
};

#endif // __POWER_MANAGER_H__
