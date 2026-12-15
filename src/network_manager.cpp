#include <Arduino.h>

#include "network_manager.h"

NetworkManager& NetworkManager::getInstance() {
    static NetworkManager instance;
    return instance;
}

NetworkManager::NetworkManager() {
    this->internal_mutex = xSemaphoreCreateRecursiveMutex();
}

BaseType_t NetworkManager::acquire() {
    if (this->internal_mutex == NULL) {
        return pdFALSE;
    }
    return xSemaphoreTakeRecursive(this->internal_mutex, portMAX_DELAY);
}

void NetworkManager::release() {
    if (this->internal_mutex != NULL) {
        xSemaphoreGiveRecursive(this->internal_mutex);
    }
}