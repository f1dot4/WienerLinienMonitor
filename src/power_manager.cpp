#include <ESPmDNS.h>
#include "colors.h"
#include "config.h"
#include "eco_scheduler.h"
#include "network_manager.h"
#include "power_manager.h"
#include "resources.h"
#include "screen.h"
#include "traffic.h"
#include "web_ui.h"

namespace {

// Display order Monday..Sunday mapped to tm_wday (0=Sun..6=Sat).
const int kDisplayWeekdays[NIGHT_DAY_COUNT] = {1, 2, 3, 4, 5, 6, 0};
const char* const kDisplayWeekdayLabels[NIGHT_DAY_COUNT] = {
    "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"
};

String night_param_id(int wday) {
    return String(PARAM_ID_NIGHT_PREFIX) + String(wday);
}

const char* kTzCheckInlineHtml =
    "<button type='button' id='tz_check_btn' onclick='checkTz()' "
    "style='width:84px;margin-left:8px;display:inline-block;vertical-align:middle;padding:8px 6px;'>Check</button>"
    "<div id='tz_check_res' style='font-size:0.85em;margin-top:4px;min-height:1.2em;'></div>"
    "<script>"
    "function checkTz(){"
      "var zEl=document.getElementById('tz');"
      "var res=document.getElementById('tz_check_res');"
      "var btn=document.getElementById('tz_check_btn');"
      "var z=zEl?zEl.value.trim():'';"
      "btn.disabled=true;res.style.color='#555';res.textContent='Checking...';"
      "var body='tz='+encodeURIComponent(z);"
      "fetch('/api/tz-check',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body})"
      ".then(function(r){return r.json().then(function(j){return {status:r.status,data:j};});})"
      ".then(function(x){"
        "res.style.color=x.data.ok?'#080':'#b00';"
        "res.textContent=x.data.detail||('HTTP '+x.status);"
      "})"
      ".catch(function(e){res.style.color='#b00';res.textContent='Error: '+e;})"
      ".finally(function(){btn.disabled=false;});"
    "}"
    "</script>";

const char* kPollCheckInlineHtml =
    "<button type='button' id='poll_check_btn' onclick='checkPollUrl()' "
    "style='width:84px;margin-left:8px;display:inline-block;vertical-align:middle;padding:8px 6px;'>Check</button>"
    "<div id='poll_check_res' style='font-size:0.85em;margin-top:4px;min-height:1.2em;'></div>"
    "<script>"
    "function checkPollUrl(){"
      "var uEl=document.getElementById('poll_url');"
      "var tEl=document.getElementById('poll_token');"
      "var res=document.getElementById('poll_check_res');"
      "var btn=document.getElementById('poll_check_btn');"
      "var u=uEl?uEl.value.trim():'';"
      "var t=tEl?tEl.value.trim():'';"
      "if(!u){res.style.color='#b00';res.textContent='Enter a Polling URL first.';return;}"
      "btn.disabled=true;res.style.color='#555';res.textContent='Checking...';"
      "var body='url='+encodeURIComponent(u)+'&token='+encodeURIComponent(t);"
      "fetch('/api/poll-check',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body})"
      ".then(function(r){return r.json().then(function(j){return {status:r.status,data:j};});})"
      ".then(function(x){"
        "res.style.color=x.data.ok?'#080':'#b00';"
        "res.textContent=x.data.detail||('HTTP '+x.status);"
      "})"
      ".catch(function(e){res.style.color='#b00';res.textContent='Error: '+e;})"
      ".finally(function(){btn.disabled=false;});"
    "}"
    "</script>";

WiFiManagerParameter* g_param_eco = nullptr;
WiFiManagerParameter* g_param_rbl = nullptr;
WiFiManagerParameter* g_param_eva = nullptr;
WiFiManagerParameter* g_param_count = nullptr;
WiFiManagerParameter* g_param_filter_rbl = nullptr;
WiFiManagerParameter* g_param_filter_eva = nullptr;
WiFiManagerParameter* g_param_tz = nullptr;
WiFiManagerParameter* g_param_night[NIGHT_DAY_COUNT] = {nullptr};
WiFiManagerParameter* g_param_poll_url = nullptr;
WiFiManagerParameter* g_param_poll_token = nullptr;
WiFiManagerParameter* g_param_poll_interval = nullptr;

} // namespace

PowerManager::PowerManager()
    : http_mutex(nullptr),
      eco_mutex(nullptr),
      task_screen(nullptr),
      task_reconfigure(nullptr),
      bl_pwm_channel(0),
      use_bl_pwm(false),
      _is_portal_active(false),
      _is_portal_session(false) {
    this->http_mutex = xSemaphoreCreateRecursiveMutex();
    this->eco_mutex = xSemaphoreCreateRecursiveMutex();
}

PowerManager& PowerManager::getInstance() {
    static PowerManager instance;
    return instance;
}

void PowerManager::configure_wifi_manager() {
    Configuration& config = Configuration::getInstance();
    static String prompt_eco = StringDatabase::GetPowerModePrompt();
    static String prompt_rbl = StringDatabase::GetRBLPrompt();
    static String prompt_eva = StringDatabase::GetEVAPrompt();
    static String prompt_count = StringDatabase::GetLineCountPrompt(
        LIMIT_MIN_NUMBER_LINES, LIMIT_MAX_NUMBER_LINES, DEFAULT_NUMBER_LINES
    );
    static String prompt_filter_rbl = StringDatabase::GetRBLFilterPrompt();
    static String prompt_filter_eva = StringDatabase::GetEVAFilterPrompt();
    static String prompt_tz = StringDatabase::GetTimezonePrompt();
    static String html_night_header_str = String("<hr>") + StringDatabase::GetNightHeaderHtml();
    static String prompt_night_days[NIGHT_DAY_COUNT];
    static String ids_night_days[NIGHT_DAY_COUNT];
    static String prompt_poll_url = StringDatabase::GetPollUrlPrompt();
    static String prompt_poll_token = StringDatabase::GetPollTokenPrompt();
    static String prompt_poll_interval = StringDatabase::GetPollIntervalPrompt();

    static WiFiManagerParameter param_eco(PARAM_ID_ECO, prompt_eco.c_str(), String(config.get_eco_mode()).c_str(), 2);
    static WiFiManagerParameter param_rbl(PARAM_ID_RBL, prompt_rbl.c_str(), config.get_rbl().c_str(), 64);
    static WiFiManagerParameter param_eva(PARAM_ID_EVA, prompt_eva.c_str(), config.get_eva().c_str(), 64);
    static WiFiManagerParameter param_count(
        PARAM_ID_COUNT,
        prompt_count.c_str(),
        String(config.get_number_lines()).c_str(),
        4
    );
    static WiFiManagerParameter param_filter_rbl(
        PARAM_ID_FILTER_RBL, prompt_filter_rbl.c_str(), config.get_rbl_filter().c_str(), 64
    );
    static WiFiManagerParameter param_filter_eva(
        PARAM_ID_FILTER_EVA, prompt_filter_eva.c_str(), config.get_eva_filter().c_str(), 64
    );
    static WiFiManagerParameter param_tz(
        PARAM_ID_TZ,
        prompt_tz.c_str(),
        config.get_timezone().c_str(),
        64,
        "placeholder='UTC0 or CET-1CEST,M3.5.0,M10.5.0/3' "
        "style='width:calc(100% - 92px);display:inline-block;vertical-align:middle;'"
    );
    static WiFiManagerParameter html_tz_check(kTzCheckInlineHtml);
    static WiFiManagerParameter html_night_header(html_night_header_str.c_str());

    g_param_eco = &param_eco;
    g_param_rbl = &param_rbl;
    g_param_eva = &param_eva;
    g_param_count = &param_count;
    g_param_filter_rbl = &param_filter_rbl;
    g_param_filter_eva = &param_filter_eva;
    g_param_tz = &param_tz;

    static WiFiManagerParameter param_poll_url(
        PARAM_ID_POLL_URL,
        prompt_poll_url.c_str(),
        config.get_poll_url().c_str(),
        192,
        "placeholder='http://homeassistant.local:8123/api/states/binary_sensor.globalpresence' "
        "style='width:calc(100% - 92px);display:inline-block;vertical-align:middle;'"
    );
    static WiFiManagerParameter html_poll_check(kPollCheckInlineHtml);
    static WiFiManagerParameter param_poll_token(
        PARAM_ID_POLL_TOKEN,
        prompt_poll_token.c_str(),
        "",
        256,
        "type='password' autocomplete='off' placeholder='Leave blank to keep existing token'"
    );
    static WiFiManagerParameter param_poll_interval(
        PARAM_ID_POLL_INTERVAL,
        prompt_poll_interval.c_str(),
        String(config.get_poll_interval_sec()).c_str(),
        6,
        "type='number' min='0' max='86400'"
    );

    g_param_poll_url = &param_poll_url;
    g_param_poll_token = &param_poll_token;
    g_param_poll_interval = &param_poll_interval;

    static WiFiManagerParameter html_hline("<hr>");

    wifi_manager.addParameter(&param_eco);
    wifi_manager.addParameter(&html_hline);
    wifi_manager.addParameter(&param_rbl);
    wifi_manager.addParameter(&param_filter_rbl);
    wifi_manager.addParameter(&html_hline);
    wifi_manager.addParameter(&param_eva);
    wifi_manager.addParameter(&param_filter_eva);
    wifi_manager.addParameter(&html_hline);
    wifi_manager.addParameter(&param_count);
    wifi_manager.addParameter(&html_hline);
    wifi_manager.addParameter(&param_tz);
    wifi_manager.addParameter(&html_tz_check);
    wifi_manager.addParameter(&html_night_header);

    for (int i = 0; i < NIGHT_DAY_COUNT; i++) {
        int wday = kDisplayWeekdays[i];
        ids_night_days[i] = night_param_id(wday);
        prompt_night_days[i] = StringDatabase::GetNightDayPrompt(kDisplayWeekdayLabels[i]);
        g_param_night[wday] = new WiFiManagerParameter(
            ids_night_days[i].c_str(),
            prompt_night_days[i].c_str(),
            config.get_night_hours(wday).c_str(),
            16,
            "placeholder='23:00-06:00'"
        );
        wifi_manager.addParameter(g_param_night[wday]);
    }

    wifi_manager.addParameter(&html_hline);
    wifi_manager.addParameter(&param_poll_url);
    wifi_manager.addParameter(&html_poll_check);
    wifi_manager.addParameter(&param_poll_token);
    wifi_manager.addParameter(&param_poll_interval);
}

void PowerManager::refresh_wifi_manager_parameters() {
    Configuration& config = Configuration::getInstance();
    if (g_param_eco) g_param_eco->setValue(String(config.get_eco_mode()).c_str(), 2);
    if (g_param_rbl) g_param_rbl->setValue(config.get_rbl().c_str(), 64);
    if (g_param_eva) g_param_eva->setValue(config.get_eva().c_str(), 64);
    if (g_param_count) g_param_count->setValue(String(config.get_number_lines()).c_str(), 4);
    if (g_param_filter_rbl) g_param_filter_rbl->setValue(config.get_rbl_filter().c_str(), 64);
    if (g_param_filter_eva) g_param_filter_eva->setValue(config.get_eva_filter().c_str(), 64);
    if (g_param_tz) g_param_tz->setValue(config.get_timezone().c_str(), 64);
    for (int wday = 0; wday < NIGHT_DAY_COUNT; wday++) {
        if (g_param_night[wday]) {
            g_param_night[wday]->setValue(config.get_night_hours(wday).c_str(), 16);
        }
    }
    if (g_param_poll_url) g_param_poll_url->setValue(config.get_poll_url().c_str(), 192);
    if (g_param_poll_token) g_param_poll_token->setValue("", 256);
    if (g_param_poll_interval) {
        g_param_poll_interval->setValue(String(config.get_poll_interval_sec()).c_str(), 6);
    }
}

void PowerManager::save_wfi_manager_parameters(WiFiManager& wifi_manager){
    Configuration& config = Configuration::getInstance();
    WiFiManagerParameter** parameters = wifi_manager.getParameters();
    for(int i = 0; i < wifi_manager.getParametersCount(); i++) {
        WiFiManagerParameter& parameter = *(parameters[i]);
        const char* raw_id = parameter.getID();
        if (raw_id == nullptr) {
            continue;
        }
        String id = raw_id;
        const char* raw_val = parameter.getValue();
        String value = raw_val ? String(raw_val) : String("");
        if (id == PARAM_ID_ECO){
            config.set_eco_mode(value.toInt());
        } else if (id == PARAM_ID_RBL){
            config.set_rbl(value);
        } else if (id == PARAM_ID_EVA){
            config.set_eva(value);
        } else if (id == PARAM_ID_FILTER_RBL){
            config.set_rbl_filter(value);
        } else if (id == PARAM_ID_FILTER_EVA){
            config.set_eva_filter(value);
        } else if (id == PARAM_ID_COUNT){
            config.set_number_lines(value.toInt());
        } else if (id == PARAM_ID_TZ){
            config.set_timezone(value);
        } else if (id == PARAM_ID_POLL_URL){
            config.set_poll_url(value);
        } else if (id == PARAM_ID_POLL_TOKEN){
            if (!value.isEmpty()) {
                config.set_poll_token(value);
            }
        } else if (id == PARAM_ID_POLL_INTERVAL){
            config.set_poll_interval_sec(value.toInt());
        } else if (id.startsWith(PARAM_ID_NIGHT_PREFIX)) {
            int wday = id.substring(strlen(PARAM_ID_NIGHT_PREFIX)).toInt();
            config.set_night_hours(wday, value);
        }
    }
}

void PowerManager::register_http_routes(std::function<void(WebServer&, bool)> registrar) {
    this->http_route_registrar = registrar;
}

void PowerManager::start_http_server() {
    xSemaphoreTakeRecursive(this->http_mutex, portMAX_DELAY);
    if (this->is_portal_active() || WiFi.status() != WL_CONNECTED) {
        xSemaphoreGiveRecursive(this->http_mutex);
        return;
    }
    if (this->http_server) {
        xSemaphoreGiveRecursive(this->http_mutex);
        return;
    }
    this->http_server.reset(new WebServer(80));
    if (this->http_route_registrar) {
        this->http_route_registrar(*this->http_server, true);
    }
    this->http_server->begin();
    if (MDNS.begin("wlmonitor")) {
        MDNS.addService("http", "tcp", 80);
    }
    Serial.println(F("Runtime HTTP server started on port 80."));
    xSemaphoreGiveRecursive(this->http_mutex);
}

void PowerManager::stop_http_server() {
    xSemaphoreTakeRecursive(this->http_mutex, portMAX_DELAY);
    if (this->http_server) {
        MDNS.end();
        this->http_server->stop();
        this->http_server.reset();
        Serial.println(F("Runtime HTTP server stopped."));
    }
    xSemaphoreGiveRecursive(this->http_mutex);
}

void PowerManager::handle_http_client() {
    if (xSemaphoreTakeRecursive(this->http_mutex, 0) == pdTRUE) {
        if (this->http_server && !this->is_portal_active()) {
            this->http_server->handleClient();
        }
        xSemaphoreGiveRecursive(this->http_mutex);
    }
}

void PowerManager::setup() {
    this->configure_wifi_manager();

    // Register custom endpoints (e.g. /api/poll-check) on WiFiManager's internal server before it starts.
    wifi_manager.setWebServerCallback([this]() {
        if (this->wifi_manager.server && this->http_route_registrar) {
            this->http_route_registrar(*this->wifi_manager.server, false);
        }
    });

    wifi_manager.setAPCallback([this](WiFiManager*) {
        this->backlight_on(Configuration::getInstance().get_brightness());
        TFT_eSPI& tft = this->get_tft();
        tft.fillScreen(COLOR_BG);
        tft.setCursor(0, 0, INSTRUCTION_FONT_SIZE);
        tft.setTextColor(COLOR_TEXT_YELLOW, COLOR_BG);
        tft.println("Setup Mode Active");
        tft.println("------------------");
        tft.println("Connect to WiFi:");
        tft.setTextColor(COLOR_TEXT_GREEN);
        tft.println(StringDatabase::GetWiFissid());
    });

    // Set a 15min timeout if no client connects to the soft AP to restart ESP.
    // This is helpful to avoid the device hanging on the setup screen if it is already configured
    // because of an internet connection problem
    wifi_manager.setConfigPortalTimeout(900);
    WiFi.setSleep(false);
    // Attempt to connect to Wi-Fi
    bool isConnected = wifi_manager.autoConnect(StringDatabase::GetWiFissid().c_str());

    if (!isConnected) {
        ESP.restart();
    } else {
        WiFi.setSleep(true);
        this->_tft.fillScreen(COLOR_BG);
        this->save_wfi_manager_parameters(wifi_manager);
    }

    BaseType_t status = xTaskCreatePinnedToCore(
        this->task_config_portal,
        "task_config_portal",
        1024 * 16,
        this,
        1,
        &task_reconfigure,
        PRO_CPU_NUM
    );
    if(status != pdTRUE){
        Serial.printf("Could not create config portal task: %d\n", status);
    }
}

BaseType_t PowerManager::screen_acquire(){
    return Screen::getInstance().acquire();
}

void PowerManager::screen_release(){
     Screen::getInstance().release();
}

BaseType_t PowerManager::network_acquire(){
    return NetworkManager::getInstance().acquire();
}

void PowerManager::network_release(){
    NetworkManager::getInstance().release();
}

BaseType_t PowerManager::eco_acquire(){
    if (this->eco_mutex == nullptr) {
        return pdTRUE;
    }
    return xSemaphoreTakeRecursive(this->eco_mutex, portMAX_DELAY);
}

void PowerManager::eco_release(){
    if (this->eco_mutex != nullptr) {
        xSemaphoreGiveRecursive(this->eco_mutex);
    }
}

void PowerManager::reconfigure() {
    TraficManager& traffic_manager = TraficManager::getInstance();
    Screen& screen = Screen::getInstance();
    Configuration& config = Configuration::getInstance();

    // Free port 80 before WiFiManager binds its own WebServer(80).
    this->stop_http_server();
    this->refresh_wifi_manager_parameters();
    WiFi.setSleep(false);

    wifi_manager.setSaveParamsCallback([this]() {
        Serial.println(F("Settings saved by user!"));
        this->deactivate_portal();
    });
    // This starts the "Config Portal" on the current IP address
    wifi_manager.startWebPortal();
    if(traffic_manager.acquire() == pdTRUE){
        if(screen.acquire() == pdTRUE){
            // Suspend Screen Updates
            this->task_suspend();

            this->_tft.fillScreen(COLOR_BG);
            this->_tft.setCursor(0, 0, INSTRUCTION_FONT_SIZE);
            this->_tft.setTextColor(COLOR_TEXT_YELLOW, COLOR_BG);
            this->_tft.println("Config Mode Active");
            this->_tft.println("------------------");
            this->_tft.println("Connect via Browser:");
            this->_tft.setTextColor(COLOR_TEXT_GREEN);
            this->_tft.println("http://" + WiFi.localIP().toString());
            this->_tft.setTextColor(COLOR_TEXT_YELLOW);
            this->_tft.println("\nPress [Button] twice to exit");

            this->_is_portal_active = true;
            while (this->_is_portal_active) {
                wifi_manager.process();
                vTaskDelay(pdMS_TO_TICKS(50));
            }

            String prev_rbl = config.get_rbl();
            String prev_rbl_filter = config.get_rbl_filter();
            String prev_eva = config.get_eva();
            String prev_eva_filter = config.get_eva_filter();

            this->save_wfi_manager_parameters(wifi_manager);
            apply_timezone(config.get_timezone());

            bool wl_changed = (prev_rbl != config.get_rbl() || prev_rbl_filter != config.get_rbl_filter());
            bool oebb_changed = (prev_eva != config.get_eva() || prev_eva_filter != config.get_eva_filter());
            queue_reload_actions(false, wl_changed, oebb_changed);

            wifi_manager.stopWebPortal();

            this->_tft.fillScreen(COLOR_BG);
            this->_tft.setCursor(0,0);
            this->_tft.println("\n\nConnecting to WiFi...");

            if (!wifi_manager.autoConnect()) {
                ESP.restart();
            } else {
                WiFi.setSleep(true);
                this->_tft.fillScreen(COLOR_BG);
                if (!this->is_eco_active()) {
                    this->task_resume();
                }
            }
            screen.release();
        }
        traffic_manager.release();
    }
}

bool PowerManager::is_portal_active(){
    return this->_is_portal_session || wifi_manager.getWebPortalActive();
}

void PowerManager::deactivate_portal(){
    this->_is_portal_active = false;
}

void PowerManager::begin(double brightness){
  _tft.begin();
  display_off();
  _tft.setRotation(1);
  _tft.fillScreen(COLOR_BG);
  setup_backlight_pwm();
  delay(50);
  if (Configuration::getInstance().get_eco_mode_state() == ECO_OFF) {
    backlight_on(brightness);
  }
}

void PowerManager::draw(){
    BaseType_t status = xTaskCreatePinnedToCore(task_screen_update, "task_screen_update", 1024 * 16, NULL, 1, &task_screen, APP_CPU_NUM);
    if (status != pdPASS) {
        Serial.printf("Could not create screen update task: %d\n", status);
    }
}

double PowerManager::get_brightness(){
    if (this->is_dimming_enabled()) {
        int current_level = ledcRead(bl_pwm_channel);
        double y = double(current_level) / DEFAULT_MAX_LEVEL;
        if (y <= 0.0) return 0.0;
        double brightness;
        if (y > 0.008856) {
            brightness = (116.0 * pow(y, 0.3333)) - 16.0;
        } else {
            brightness = 903.3 * y;
        }
        return fmax(0.0, fmin(100.0, brightness));
    } else {
        return digitalRead(TFT_BL) * 100.0;
    }
}

bool PowerManager::is_dimming_enabled(){
    return use_bl_pwm;
}

bool PowerManager::is_backlight_on(){
    if (this->is_dimming_enabled()) {
        return ledcRead(bl_pwm_channel) > 0;
    } else {
        return digitalRead(TFT_BL) == TFT_BACKLIGHT_ON;
    }
}

void PowerManager::backlight_on(double brightness){
    if (this->is_dimming_enabled()) {
        backlight_dim(brightness, DEFAULT_DURATION);
    } else {
        digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);
    }
}

void PowerManager::backlight_off(double brightness){
    if (this->is_dimming_enabled()) {
        backlight_dim(brightness, DEFAULT_DURATION);
    } else {
        digitalWrite(TFT_BL, LOW);
    }
}

void PowerManager::setup_backlight_pwm() {
    int prev_duty = 0;
    if(this->is_dimming_enabled()){
        prev_duty = ledcRead(bl_pwm_channel);
        ledcDetachPin(TFT_BL);
        use_bl_pwm = false;
    }
    for (bl_pwm_channel = 0; bl_pwm_channel < 16; bl_pwm_channel++){
        if (ledcSetup(bl_pwm_channel, DEFAULT_PWM_FREQUENCY, DEFAULT_PWM_RESOLUTION) != 0){
            ledcAttachPin(TFT_BL, bl_pwm_channel);
            ledcWrite(bl_pwm_channel, prev_duty);
            use_bl_pwm = true;
            break;
        }
    }
}

void PowerManager::backlight_fade_in(int target_level, int duration) {
    int brightness = ledcRead(bl_pwm_channel);
    int number_steps = abs(target_level - brightness);
    if (number_steps == 0) return;
    int step_delay = duration / number_steps;
    for (int dutyCycle = brightness; dutyCycle <= target_level; dutyCycle++) {
        ledcWrite(bl_pwm_channel, dutyCycle);
        delay(step_delay);
    }
}

void PowerManager::backlight_fade_out(int target_level, int duration) {
    int brightness = ledcRead(bl_pwm_channel);
    int number_steps = abs(target_level - brightness);
    if (number_steps == 0) return;
    int step_delay = duration / number_steps;
    for (int dutyCycle = brightness; dutyCycle >= target_level; dutyCycle--) {
        ledcWrite(bl_pwm_channel, dutyCycle);
        delay(step_delay);
    }
}

void PowerManager::backlight_dim(double brightness, int duration) {
    brightness = min(max(brightness, 0.0), 100.0);
    int current_brightness = ledcRead(bl_pwm_channel);
    int target_level = lround(pow(brightness/100.0, 2.8) * DEFAULT_MAX_LEVEL);
    if (current_brightness < target_level) {
        backlight_fade_in(target_level, duration);
    } else if (current_brightness > target_level) {
        backlight_fade_out(target_level, duration);
    }
}

void PowerManager::display_off() {
    backlight_off(0.0);
}

void PowerManager::display_on() {
    Configuration& config = Configuration::getInstance();
    backlight_on(config.get_brightness());
}

void PowerManager::set_cpu_frequency(int f) {
    setCpuFrequencyMhz(f);
    if(this->is_dimming_enabled()){
        setup_backlight_pwm(); // Resync the PWM signal with updated cpu signal
    }
}

void PowerManager::bluetooth_start() {
    btStart();
}

void PowerManager::bluetooth_stop() {
    btStop();
}

bool PowerManager::wifi_start() {
    NetworkManager& network = NetworkManager::getInstance();
    if (network.acquire() != pdTRUE) {
        return false;
    }
    if (WiFi.status() == WL_CONNECTED) {
        network.release();
        return true;
    }
    Serial.print(F("Reconnecting WiFi"));
    WiFi.mode(WIFI_STA);
    WiFi.begin();
    int attempt = 0;
    while (WiFi.status() != WL_CONNECTED && attempt < 10) {
        delay(500);
        Serial.print(".");
        attempt++;
    }
    Serial.print("\n");
    bool connected = (WiFi.status() == WL_CONNECTED);
    network.release();
    return connected;
}

void PowerManager::wifi_stop() {
    // Stop HTTP server before acquiring NetworkManager so an in-flight /api/poll-check
    // (which holds http_mutex while acquiring NetworkManager) cannot deadlock.
    this->stop_http_server();
    NetworkManager& network = NetworkManager::getInstance();
    if (network.acquire() == pdTRUE) {
        WiFi.disconnect(true);
        delay(10);
        WiFi.mode(WIFI_OFF);
        network.release();
    }
}

void PowerManager::notify_reconfiguration(){
    xTaskNotifyGive(this->task_reconfigure);
}

void PowerManager::task_suspend(){
    if(task_screen != nullptr){
        TraficManager& traffic_manager = TraficManager::getInstance();
        Screen& screen = Screen::getInstance();
        if (traffic_manager.acquire() == pdTRUE) {
            if (screen.acquire() == pdTRUE) {
                eTaskState tstate = eTaskGetState(task_screen);
                if(tstate == eRunning || tstate == eReady || tstate == eBlocked){
                    vTaskSuspend(task_screen);
                }
                screen.release();
            }
            traffic_manager.release();
        }
    }
}

void PowerManager::task_resume(){
    if(task_screen != nullptr){
        eTaskState tstate = eTaskGetState(task_screen);
        if(tstate == eSuspended){
            vTaskResume(task_screen);
        }
    }
}

bool PowerManager::is_eco_active() {
    Configuration& config = Configuration::getInstance();
    EcoModeState eco_state = config.get_eco_mode_state();
    return eco_state == ECO_ON || eco_state == ECO_AUTOMATIC_ON;
}

void PowerManager::eco_mode_on() {
    Configuration& config = Configuration::getInstance();
    this->eco_mode_on(config.get_eco_mode());
}

void PowerManager::eco_mode_on(EcoMode mode) {
    Configuration& config = Configuration::getInstance();
    config.set_active_eco_mode(mode);
    switch (mode) {
        case ECO_HEAVY:
            display_off();
            wifi_stop();
            task_suspend();
            this->_tft.fillScreen(COLOR_BG);
            set_cpu_frequency(80);
            break;
        case ECO_MEDIUM:
            display_off();
            task_suspend();
            this->_tft.fillScreen(COLOR_BG);
            set_cpu_frequency(80);
            break;
        case ECO_LIGHT:
            display_off();
            task_suspend();
            this->_tft.fillScreen(COLOR_BG);
            set_cpu_frequency(80);
            break;
        default:
            break;
    }
}

void PowerManager::eco_mode_off() {
    Configuration& config = Configuration::getInstance();
    EcoMode active_mode = config.get_active_eco_mode();
    switch (active_mode) {
        case ECO_HEAVY:
            set_cpu_frequency(240);
            // Show feedback and backlight before the blocking Wi-Fi reconnect (up to 5s).
            this->_tft.fillScreen(COLOR_BG);
            this->_tft.setCursor(0, 0, INSTRUCTION_FONT_SIZE);
            this->_tft.setTextColor(COLOR_TEXT_YELLOW, COLOR_BG);
            this->_tft.println(F("\n\n\nWaking up..."));
            display_on();
            if (wifi_start()) {
                start_http_server();
            }
            this->_tft.fillScreen(COLOR_BG);
            task_resume();
            break;
        case ECO_MEDIUM:
            set_cpu_frequency(240);
            task_resume();
            start_http_server();
            display_on();
            break;
        case ECO_LIGHT:
            set_cpu_frequency(240);
            task_resume();
            start_http_server();
            display_on();
            break;
        default:
            break;
    }
}

void PowerManager::task_config_portal(void *pvParameters) {
    Configuration& config = Configuration::getInstance();
    PowerManager* pm = (PowerManager*)pvParameters;

    while(true) {
        // Wait here indefinitely until the Button Task sends a notification
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        Serial.println(F("Config Task: Starting Portal..."));

        pm->_is_portal_session = true;
        if (pm->eco_acquire() == pdTRUE) {
            if (pm->is_eco_active()){
                if(config.get_active_eco_mode() == ECO_HEAVY) {
                    pm->wifi_start();
                }
                pm->backlight_on(100);
            }
            pm->eco_release();
        }
        pm->reconfigure();
        if (pm->eco_acquire() == pdTRUE) {
            pm->_is_portal_session = false;
            if (pm->is_eco_active()) {
                pm->eco_mode_on(config.get_active_eco_mode());
            }
            if (!pm->is_eco_active() || config.get_active_eco_mode() != ECO_HEAVY) {
                pm->start_http_server();
            }
            pm->eco_release();
        } else {
            pm->_is_portal_session = false;
        }
    }
}
