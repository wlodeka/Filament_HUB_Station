#pragma once
#ifdef FILAMENT_HUB_U1
#include <Arduino.h>
#include <WebServer.h>
const __FlashStringHelper* editionSpoolForm();
void editionSpoolWebRoutes(WebServer& server);
#endif
