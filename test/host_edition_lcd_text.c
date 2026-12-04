/* Link against the project's LVGL and Edition fonts. The host allocator is
 * sufficient for text measurement and does not model ESP32 heap behaviour. */
#include <stdlib.h>
#include "lvgl.h"

lv_mem_buf_arr_t lv_mem_buf;

void *lvMemAlloc(size_t size) { return malloc(size); }
void lvMemFree(void *memory) { free(memory); }
void *lvMemRealloc(void *memory, size_t size) { return realloc(memory, size); }

#if defined(_WIN32)
#define TEST_EXPORT __declspec(dllexport)
#else
#define TEST_EXPORT __attribute__((visibility("default")))
#endif

static const lv_font_t *font_for(int size) {
    switch (size) {
        case 10: return &lv_font_montserrat_ext_10;
        case 12: return &lv_font_montserrat_ext_12;
        case 14: return &lv_font_montserrat_ext_14;
        case 16: return &lv_font_montserrat_ext_16;
        case 18: return &lv_font_montserrat_ext_18;
        case 20: return &lv_font_montserrat_ext_20;
        case 24: return &lv_font_montserrat_ext_24;
        case 28: return &lv_font_montserrat_ext_28;
        default: abort();
    }
}

TEST_EXPORT int lcd_line_height(int size) {
    return lv_font_get_line_height(font_for(size));
}

TEST_EXPORT int lcd_has_glyph(int size, uint32_t codepoint) {
    lv_font_glyph_dsc_t glyph;
    return lv_font_get_glyph_dsc(font_for(size), &glyph, codepoint, 0) && !glyph.is_placeholder;
}

TEST_EXPORT void lcd_measure(int size, const char *text, int wrap_width, int *width, int *height) {
    lv_point_t bounds;
    lv_txt_get_size(&bounds, text, font_for(size), 0, 0,
                    wrap_width ? (lv_coord_t)wrap_width : LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    *width = bounds.x;
    *height = bounds.y;
}
