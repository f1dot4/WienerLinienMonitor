#include "config.h"
#include "network_manager.h"
#include "oebb.h"
#include "power_manager.h"
#include "screen.h"

void OEBBDeparture::handle_deserialisation_error(DeserializationError& error) {
    switch (error.code())
    {
        case DeserializationError::Code::InvalidInput:
            // Stream parsing fails
            Serial.printf("JSON parsing error: %S\n", error.c_str());
            break;
        case DeserializationError::Code::NoMemory:
            // Not enough memory to parse - restarting
            Serial.println(F("Not enough memory to deserialise the json from OEBB API"));
            delay(ERROR_RESET_DELAY);
            if(this->is_connected()){
                this->web_socket.disconnect();
            }
            ESP.restart();
            break;
            
        default:
            Serial.printf("JSON parsing error: %S\n", error.c_str());
            break;
    }
}

void OEBBDeparture::task_traffic(void *pvParameters) {
    OEBBDeparture* instance = (OEBBDeparture*)pvParameters;
    NetworkManager& network = NetworkManager::getInstance();
    while(true) {
        if (instance->web_socket.isConnected()) {
            // close() suspends this task only between loop frames.
            if (network.acquire() == pdTRUE) {
                instance->web_socket.loop();
                network.release();
            }
        } else if (network.acquire() == pdTRUE) {
            // If disconnected, loop() implies a heavy Reconnect Handshake!
            instance->web_socket.loop();
            network.release();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void OEBBDeparture::event(WStype_t type, uint8_t * payload, size_t length) {
    static JsonDocument filter;
    if(filter["jsonrpc"].isNull()){
        filter["jsonrpc"] = true;
        filter["method"] = true;
        filter["id"] = true;

        JsonObject filter_data = filter["params"]["data"].to<JsonObject>();
        filter_data["specialNotices"] = true;

        JsonObject filter_departures = filter_data["departures"].add<JsonObject>();
        filter_departures["destination"]["default"] = true;
        filter_departures["expected"] = true;
        filter_departures["flags"] = true;
        filter_departures["line"] = true;
        // filter_departures["prioritizedVias"] = true;
        // filter_departures["remarks"] = true;
        filter_departures["scheduled"] = true;
        filter_departures["track"] = true;
        // filter_departures["via"] = true;
    }
    NetworkManager& network = NetworkManager::getInstance();
    if(type == WStype_TEXT){
        if(network.acquire() == pdTRUE){
            JsonDocument data;
            DeserializationError error = deserializeJson(
                data, payload, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(10)
            );
            if (error) {
                handle_deserialisation_error(error);
            } else if (data["method"].as<String>() == "update") {
                // Send response to server
                JsonDocument response;
                response["jsonrpc"] = data["jsonrpc"];
                response["result"] = JsonVariant();
                response["id"] = data["id"];
                response.shrinkToFit(); // Frees unused heap bytes before serialization
                String tmp;
                serializeJson(response, tmp);
                this->web_socket.sendTXT(tmp);
                if (xSemaphoreTake(this->internal_mutex, portMAX_DELAY) == pdTRUE) {
                    this->monitors.clear();
                    this->fill_monitors_from_json(data);
                    this->monitors.shrink_to_fit();
                    Serial.printf("Merged into %d monitors.\n", this->monitors.size());
                    xSemaphoreGive(this->internal_mutex);
                    // Notify data coordinator of data update
                    xTaskNotifyGive(this->notification);
                }
            }
            network.release();
        }
    } else if(type == WStype_CONNECTED){
        Serial.println(F("[WS] Connected. Protocol Switched."));
    } else if(type == WStype_DISCONNECTED){
        if(payload){
            Serial.printf("[WS] Disconnected: %s\n", payload);
        } else {
            Serial.println(F("[WS] Disconnected."));
        }
    } else if(type == WStype_ERROR){
        Serial.printf("[WS] Error: %s\n", payload);
    }
}

void OEBBDeparture::get_station() {
    NetworkManager& network = NetworkManager::getInstance();
    Configuration& config = Configuration::getInstance();
    std::vector<String> unique_evas = uniqueCommaTokens(config.get_eva());
    if (!unique_evas.empty()) {
        if (unique_evas.size() > 1) {
            Serial.printf("Multiple distinct EVAs are not supported; using first EVA: %s\n", unique_evas[0].c_str());
        }
        const String& eva = unique_evas[0];
        this->station_eva = eva;
        size_t eva_length = eva.length();
        char url[80] = URL_OEBB;
        const size_t pos = strlen(url);
        if (pos + eva_length >= sizeof(url)) {
            Serial.println(F("Configured EVA exceeds URL buffer."));
            return;
        }
        if (network.acquire() == pdTRUE) {
            HTTPClient https;
            memcpy(url + pos, eva.c_str(), eva_length + 1);
            Serial.printf("Fetching: %s\n", url);

            https.begin(url);
            https.addHeader("Accept", "application/json, text/plain, */*");

            int http_code = https.GET();

            if (http_code == HTTP_CODE_OK) {
                JsonDocument root;
                DeserializationError error = deserializeJson(root, https.getStream());
                if (error) {
                    handle_deserialisation_error(error);
                } else {
                    if (!root["name"].isNull()){
                        this->station_name = root["name"].as<String>();
                    }
                    if (!root["plc"].isNull()){
                        this->station_id = root["plc"].as<String>();
                    }
                }
                Serial.printf("Station %s: %s\n", this->station_name, this->station_id);                
            } else {
                Serial.printf("HTTP Code: %d\n", http_code);
                // Currently the software causes a lot of heap fragmentation
                // This causes the SSL connection to fail, because it needs a lot of continuous RAM 
                // To fix this the original software defined a reboot interval
                // If SSL fails, the connection will be refused
                if (http_code == HTTPC_ERROR_CONNECTION_REFUSED){
                    // We restart to reset the heap
                    ESP.restart();
                }
            }
            https.end();
            network.release();
        }
    } else {
        this->station_name.clear();
        this->station_id.clear();
        this->station_eva.clear();
    }
}

void OEBBDeparture::fill_monitors_from_json(JsonDocument& root) {
    if (root["params"].isNull()) return;
    Configuration& config = Configuration::getInstance();
    time_t now = time(nullptr);
    if (now < 1609459200) {
        Serial.println(F("Couldn't get the correct time."));
    }
    const JsonObject data = root["params"]["data"];
    const JsonArray departures = data["departures"];
    const JsonArray notices = data["specialNotices"];
    std::vector<String> filters = splitCommaTokens(config.get_eva_filter());

    if (!departures.isNull()) {
        Serial.printf("Received %d monitor from OEBB API.\n", departures.size());
        for (const auto& departure : departures) {
            String line_name = departure["line"].as<String>();
            bool filter_match = filters.empty();
            for(String filter : filters){
                if(filter == line_name) {
                    filter_match = true;
                    break;
                }
            }
            if(!filter_match){
                continue;
            }
            const JsonObject dst = departure["destination"];
            // const JsonObject via = departure["via"];
            // String via_txt = Screen::ConvertGermanToLatin(via["default"].as<String>());
            // via_txt.replace("&#8203;", "");
            String stop = this->station_name + ": Platform " + departure["track"].as<String>();
            Monitor* monitor_p = findMonitor(this->monitors, line_name, stop);
            Monitor monitor;
            monitor.line = line_name;
            monitor.stop = stop;
            monitor.towards = Screen::ConvertGermanToLatin(dst["default"].as<String>());
            monitor.is_barrier_free = false;
            // Add special notices
            // struct TrafficInfo traffic_info;
            // traffic_info.related_lines.push_back(line_name);
            // traffic_info.description = info;
            // if (monitor_p) {
            //     monitor_p->traffic_info = traffic_info;
            // } else {
            //     monitor.traffic_info = traffic_info;
            // }
                    
            Vehicle vehicle;
            time_t scheduled;
            if(!departure["expected"].isNull()) {
                scheduled = departure["expected"].as<time_t>();
            } else {
                scheduled = departure["scheduled"].as<time_t>();
            }
            vehicle.countdown = static_cast<int>(difftime(scheduled, now) / 60);
            vehicle.line = monitor.line;
            vehicle.towards = monitor.towards;
            vehicle.is_barrier_free = monitor.is_barrier_free;
            vehicle.has_folding_ramp = false;
            vehicle.is_cancelled = false;
            vehicle.is_airport = false;
            JsonArray flags = departure["flags"];
            for(JsonVariant flag : flags){
                String f = flag.as<String>();
                if(f == "CANCELED") {
                    vehicle.is_cancelled = true;
                } else if(f == "AIRPORT") {
                    // ToDo add Airplane symbol to screen
                    vehicle.is_airport = true;
                }
            }
            if(vehicle.is_cancelled){
                continue;
            }
            if (monitor_p) {
                //Monitor with line name already exists -> different towards
                monitor_p->vehicles.push_back(vehicle);
            } else {
                monitor.vehicles.push_back(vehicle);
            }
            if (!monitor_p) {
                // New monitor with linename and stop
                this->monitors.push_back(monitor);
            }
        }
        for (auto& m: this->monitors) {
            // sort vehicles by arriving time
            std::sort(
                m.vehicles.begin(), m.vehicles.end(),
                [](const Vehicle& a, const Vehicle& b) {
                        return a.countdown < b.countdown;
                }
            );
        }
        if (this->station_eva.length() > 0 && !this->monitors.empty()) {
            std::vector<String> monitor_evas(this->monitors.size(), this->station_eva);
            this->monitors = buildMonitorSlots(
                this->monitors,
                monitor_evas,
                splitCommaTokens(config.get_eva())
            );
        }
    }
}

OEBBDeparture::OEBBDeparture() : internal_mutex(nullptr), handle_task_traffic(nullptr), notification(nullptr) {
    this->internal_mutex = xSemaphoreCreateMutex();
}

void OEBBDeparture::setup() {
    this->get_station();
    if (this->station_id.length() > 0){
        this->close();// If it was setup already, close the existing departure board
        String loader_url = "/abfahrtankunft/webdisplay/web_client/ws/?stationId=" + this->station_id + "&contentType=departure&staticLayout=true&page=1&offset=0&ignoreIncident=false&expandAll=false";
        this->web_socket.beginSSL("meine.oebb.at", 443, loader_url, "", "");
        this->web_socket.setExtraHeaders("Origin: https://meine.oebb.at");
        this->web_socket.onEvent([this](WStype_t type, uint8_t * payload, size_t length) {
            this->event(type, payload, length);
        });
        this->web_socket.setReconnectInterval(5000);
        if(this->handle_task_traffic == nullptr){
            BaseType_t status = xTaskCreatePinnedToCore(this->task_traffic, "WS_Task", 1024 * 24, this, 1, &handle_task_traffic, APP_CPU_NUM);
            if(status != pdTRUE){
                Serial.printf("Could not create update task for OEBB: %d\n", status);
            }
        } else {
            vTaskResume(this->handle_task_traffic);
        }
    } else {
        Serial.println(F("Setup of OEBB departure board failed."));
    }
}

void OEBBDeparture::close() {
    NetworkManager& network = NetworkManager::getInstance();
    if (network.acquire() == pdTRUE) {
        if (xSemaphoreTake(this->internal_mutex, portMAX_DELAY) == pdTRUE) {
            // Suspend WS_Task while holding NetworkManager and internal_mutex so it cannot
            // be paused mid-lock, then disconnect the WebSocket cleanly.
            if (this->handle_task_traffic != nullptr &&
                eTaskGetState(this->handle_task_traffic) != eSuspended) {
                vTaskSuspend(this->handle_task_traffic);
            }
            if (this->web_socket.isConnected()) {
                this->web_socket.disconnect();
            }
            xSemaphoreGive(this->internal_mutex);
        }
        network.release();
    }
}

void OEBBDeparture::reload() {
    PowerManager& pm = PowerManager::getInstance();
    pm.eco_acquire();
    this->close();
    if (xSemaphoreTake(this->internal_mutex, portMAX_DELAY) == pdTRUE) {
        this->monitors.clear();
        this->station_name.clear();
        this->station_id.clear();
        this->station_eva.clear();
        xSemaphoreGive(this->internal_mutex);
    }
    if (this->notification != nullptr) {
        xTaskNotifyGive(this->notification);
    }
    if (Configuration::getInstance().get_eva().length() > 0 &&
        !pm.is_eco_active()) {
        this->setup();
    }
    pm.eco_release();
}

bool OEBBDeparture::is_connected() {
    return this->web_socket.isConnected();
}

void OEBBDeparture::set_notification(TaskHandle_t task){
    this->notification = task;
}

void OEBBDeparture::get_latest_snapshot(std::vector<Monitor>& data){
    data.clear();
    // Lock briefly just to copy the internal vector
    if (xSemaphoreTake(this->internal_mutex, portMAX_DELAY) == pdTRUE) {
        data.insert(data.end(), this->monitors.begin(), this->monitors.end());
        xSemaphoreGive(this->internal_mutex);
    }
}
