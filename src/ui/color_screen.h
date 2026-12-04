#pragma once
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#include <lvgl.h>
void openColorScreen(lv_obj_t* parent, void (*use)(const char*) = nullptr, bool existing = false);
void openColorFromHeader(lv_obj_t* header);
void openColorSetup(lv_obj_t* parent);
bool colorHeaderActive();
void closeColorOverlay();
#endif
