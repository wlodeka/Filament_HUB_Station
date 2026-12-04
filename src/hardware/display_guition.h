#pragma once

#include <lvgl.h>

bool guitionDisplayBegin();
void guitionDisplayFill(int x, int y, int width, int height, const lv_color_t* pixels);
void guitionDisplayPresent();
uint8_t guitionDisplayReadTouch(uint16_t& x, uint16_t& y);
void guitionDisplaySetBrightness(uint8_t brightness);
