#pragma once

#include <esp_app_desc.h>
#include <esp_app_format.h>
#include <stddef.h>
#include <stdint.h>

// The ESP32-S3 app image places the custom descriptor just after esp_app_desc_t.
static constexpr size_t GUITION_ID_OFFSET =
    sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
static constexpr size_t GUITION_IMAGE_PREFIX = GUITION_ID_OFFSET + 36;
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
#define FIRMWARE_IDENTITY "FILAMENT-HUB:GUITION-JC3248W535:U1"
#elif defined(FILAMENT_HUB_U1)
#define FIRMWARE_IDENTITY "FILAMENT-HUB:WT32-SC01-PLUS:U1"
#elif defined(SPOOLMANSCALE_GUITION)
#define FIRMWARE_IDENTITY "SPOOLMANSCALE:GUITION-JC3248W535"
#endif

bool otaMatchesFirmware(const uint8_t* prefix);
