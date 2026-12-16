#include "config.h"
#include "eco_scheduler.h"

Configuration::Configuration()
    : lock(nullptr),
      ram_number_lines(DEFAULT_NUMBER_LINES),
      ram_eco_mode(ECO_LIGHT),
      ram_present_eco_mode(NO_ECO),
      ram_active_eco_mode(ECO_LIGHT),
      ram_eco_state(ECO_OFF),
      ram_brightness(100.0),
      ram_poll_interval_sec(DEFAULT_POLL_INTERVAL_SEC) {
    this->lock = xSemaphoreCreateRecursiveMutex();
}

Configuration& Configuration::getInstance() {
    static Configuration instance;
    return instance;
}

String Configuration::night_pref_key(int wday) {
    return "NIGHT_" + String(wday);
}

void Configuration::load() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->begin(true);
    this->ram_number_lines = this->verify_number_lines(this->db.getInt(PREF_NUM_LINES, DEFAULT_NUMBER_LINES));
    this->ram_rbl = this->db.getString(PREF_RBL);
    this->ram_rbl_filter = this->db.getString(PREF_RBL_FILTER);
    this->ram_eva = this->db.getString(PREF_EVA);
    this->ram_eva_filter = this->db.getString(PREF_EVA_FILTER);
    this->ram_eco_mode = static_cast<EcoMode>(this->db.getInt(PREF_ECO_MODE, ECO_LIGHT));
    int32_t present_mode = this->db.getInt(PREF_PRESENT_ECO, NO_ECO);
    if (present_mode < NO_ECO || present_mode > ECO_HEAVY) {
        present_mode = NO_ECO;
    }
    this->ram_present_eco_mode = static_cast<EcoMode>(present_mode);
    this->ram_active_eco_mode = static_cast<EcoMode>(
        this->db.getInt(PREF_ACTIVE_ECO, static_cast<int32_t>(this->ram_eco_mode))
    );
    this->ram_eco_state = static_cast<EcoModeState>(this->db.getInt(PREF_ECO_STATE, ECO_OFF));
    this->ram_brightness = this->db.getDouble(PREF_BRIGHTNESS, 100.0);
    this->ram_timezone = this->db.getString(PREF_TZ, "");
    for (int wday = 0; wday < NIGHT_DAY_COUNT; wday++) {
        String key = night_pref_key(wday);
        this->ram_night_hours[wday] = normalize_night_window(this->db.getString(key.c_str(), ""));
    }
    this->ram_poll_url = this->db.getString(PREF_POLL_URL, "");
    this->ram_poll_token = this->db.getString(PREF_POLL_TOKEN, "");
    this->ram_poll_interval_sec = this->verify_poll_interval(
        this->db.getInt(PREF_POLL_INTERVAL, DEFAULT_POLL_INTERVAL_SEC)
    );
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

void Configuration::clear() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->begin();
    this->db.clear();
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

void Configuration::begin(bool read_only) {
    this->db.begin(NS_SETTINGS, read_only);
}

void Configuration::end() {
    this->db.end();
}

int32_t Configuration::verify_number_lines(int32_t value) {
    switch (value) {
      case LIMIT_MIN_NUMBER_LINES ... LIMIT_MAX_NUMBER_LINES:
        return value;
      default:
        return DEFAULT_NUMBER_LINES;
    }
}

int32_t Configuration::verify_poll_interval(int32_t seconds) {
    if (seconds <= 0) {
        return 0;
    }
    if (seconds < MIN_POLL_INTERVAL_SEC) {
        return MIN_POLL_INTERVAL_SEC;
    }
    if (seconds > MAX_POLL_INTERVAL_SEC) {
        return MAX_POLL_INTERVAL_SEC;
    }
    return seconds;
}

void Configuration::set_number_lines(int32_t value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_number_lines = this->verify_number_lines(value);
    this->begin();
    this->db.putInt(PREF_NUM_LINES, this->ram_number_lines);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

int32_t Configuration::get_number_lines() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    int32_t value = this->ram_number_lines;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_rbl_filter(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_rbl_filter = value;
    this->ram_rbl_filter.trim();
    this->begin();
    this->db.putString(PREF_RBL_FILTER, this->ram_rbl_filter);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_rbl_filter() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_rbl_filter;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_eva_filter(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_eva_filter = value;
    this->ram_eva_filter.trim();
    this->begin();
    this->db.putString(PREF_EVA_FILTER, this->ram_eva_filter);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_eva_filter() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_eva_filter;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_rbl(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_rbl = value;
    this->ram_rbl.trim();
    this->begin();
    this->db.putString(PREF_RBL, this->ram_rbl);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_rbl() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_rbl;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_eva(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_eva = value;
    this->ram_eva.trim();
    this->begin();
    this->db.putString(PREF_EVA, this->ram_eva);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_eva() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_eva;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_eco_mode(EcoMode value) {
    this->set_eco_mode(static_cast<int32_t>(value));
}

void Configuration::set_eco_mode(int32_t value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    if (value < NO_ECO || value > ECO_HEAVY) {
        value = ECO_LIGHT;
    }
    this->ram_eco_mode = static_cast<EcoMode>(value);
    this->begin();
    this->db.putInt(PREF_ECO_MODE, value);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

EcoMode Configuration::get_eco_mode() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    EcoMode value = this->ram_eco_mode;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_present_eco_mode(EcoMode value) {
    this->set_present_eco_mode(static_cast<int32_t>(value));
}

void Configuration::set_present_eco_mode(int32_t value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    if (value < NO_ECO || value > ECO_HEAVY) {
        value = NO_ECO;
    }
    this->ram_present_eco_mode = static_cast<EcoMode>(value);
    this->begin();
    this->db.putInt(PREF_PRESENT_ECO, value);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

EcoMode Configuration::get_present_eco_mode() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    EcoMode value = this->ram_present_eco_mode;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_active_eco_mode(EcoMode value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    if (value < NO_ECO || value > ECO_HEAVY) {
        value = this->ram_eco_mode;
    }
    this->ram_active_eco_mode = value;
    this->begin();
    this->db.putInt(PREF_ACTIVE_ECO, static_cast<int32_t>(value));
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

EcoMode Configuration::get_active_eco_mode() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    EcoMode value = this->ram_active_eco_mode;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_eco_mode_state(EcoModeState value) {
    this->set_eco_mode_state(static_cast<int32_t>(value));
}

void Configuration::set_eco_mode_state(int32_t value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    if (value < ECO_OFF || value > ECO_AUTOMATIC_ON) {
        value = ECO_OFF;
    }
    this->ram_eco_state = static_cast<EcoModeState>(value);
    this->begin();
    this->db.putInt(PREF_ECO_STATE, value);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

EcoModeState Configuration::get_eco_mode_state() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    EcoModeState value = this->ram_eco_state;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_brightness(double value) {
    if (value < 0.0) value = 0.0;
    if (value > 100.0) value = 100.0;
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_brightness = value;
    this->begin();
    this->db.putDouble(PREF_BRIGHTNESS, value);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

double Configuration::get_brightness() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    double value = this->ram_brightness;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_timezone(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_timezone = value;
    this->ram_timezone.trim();
    this->begin();
    this->db.putString(PREF_TZ, this->ram_timezone);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_timezone() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_timezone;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_night_hours(int wday, const String& value) {
    if (wday < 0 || wday >= NIGHT_DAY_COUNT) {
        return;
    }
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_night_hours[wday] = normalize_night_window(value);
    String key = night_pref_key(wday);
    this->begin();
    this->db.putString(key.c_str(), this->ram_night_hours[wday]);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_night_hours(int wday) {
    if (wday < 0 || wday >= NIGHT_DAY_COUNT) {
        return "";
    }
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_night_hours[wday];
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_poll_url(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_poll_url = value;
    this->ram_poll_url.trim();
    this->begin();
    this->db.putString(PREF_POLL_URL, this->ram_poll_url);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_poll_url() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_poll_url;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_poll_token(const String& value) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_poll_token = value;
    this->ram_poll_token.trim();
    this->begin();
    this->db.putString(PREF_POLL_TOKEN, this->ram_poll_token);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

String Configuration::get_poll_token() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    String value = this->ram_poll_token;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}

void Configuration::set_poll_interval_sec(int32_t seconds) {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    this->ram_poll_interval_sec = this->verify_poll_interval(seconds);
    this->begin();
    this->db.putInt(PREF_POLL_INTERVAL, this->ram_poll_interval_sec);
    this->end();
    xSemaphoreGiveRecursive(this->lock);
}

int32_t Configuration::get_poll_interval_sec() {
    xSemaphoreTakeRecursive(this->lock, portMAX_DELAY);
    int32_t value = this->ram_poll_interval_sec;
    xSemaphoreGiveRecursive(this->lock);
    return value;
}
