#ifndef __WEB_UI_H__
#define __WEB_UI_H__

#include <WebServer.h>
#include "config.h"

enum class PendingEcoRequest {
    None = 0,
    HeavyOn,
    MediumOn,
    LightOn,
    Off
};

struct PendingControlActions {
    PendingEcoRequest eco = PendingEcoRequest::None;
    EcoModeState eco_state = ECO_AUTOMATIC_ON;
    bool reload_tz = false;
    bool reload_wl = false;
    bool reload_oebb = false;
    bool reboot = false;
};

void queue_eco_request(PendingEcoRequest req, EcoModeState state = ECO_AUTOMATIC_ON);
void queue_reload_actions(bool reload_tz, bool reload_wl, bool reload_oebb);
void queue_reboot_request();
PendingControlActions take_pending_control_actions();

/**
 * @brief Register HTTP API routes (and full WebUI + OTA when include_full_ui is true).
 */
void register_web_ui_routes(WebServer& server, bool include_full_ui);

#endif // __WEB_UI_H__
