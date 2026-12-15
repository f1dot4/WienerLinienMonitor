#ifndef __OEBB_H__
#define __OEBB_H__

#include <time.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WebSocketsClient.h> // Library: WebSockets by Markus Sattler
#include "json.h"

#include "traffic.h"

#define URL_OEBB "https://meine.oebb.at/abfahrtankunft/api/evaNrs/"

class OEBBDeparture {
    private:
        WebSocketsClient web_socket;
        String station_name;
        String station_id;
        String station_eva;
        SemaphoreHandle_t internal_mutex;
        TaskHandle_t handle_task_traffic;
        TaskHandle_t notification;
        std::vector<Monitor> monitors;
        
        static void task_traffic(void *pvParameters);

        void event(WStype_t type, uint8_t * payload, size_t length);
        
        void get_station();

        void fill_monitors_from_json(JsonDocument& root);

        void handle_deserialisation_error(DeserializationError& error);
        
    public:
        explicit OEBBDeparture();

        void setup();

        void close();

        void reload();

        bool is_connected();

        void set_notification(TaskHandle_t task);

        void get_latest_snapshot(std::vector<Monitor>& data);
};

#endif//__OEBB_H__