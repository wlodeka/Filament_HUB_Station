#include "ota_guition.h"
#include <cstring>

#ifdef FIRMWARE_IDENTITY
static_assert(sizeof(FIRMWARE_IDENTITY) <= GUITION_IMAGE_PREFIX - GUITION_ID_OFFSET);
extern "C" const char guition_firmware_identity[sizeof(FIRMWARE_IDENTITY)]
    __attribute__((section(".rodata_custom_desc"), aligned(4), used)) =
    FIRMWARE_IDENTITY;
#endif

bool otaMatchesFirmware(const uint8_t* prefix) {
  esp_image_header_t image;
  uint32_t appMagic;
  memcpy(&image, prefix, sizeof(image));
  memcpy(&appMagic, prefix + sizeof(image) + sizeof(esp_image_segment_header_t), sizeof(appMagic));
  if (image.magic != ESP_IMAGE_HEADER_MAGIC || image.chip_id != ESP_CHIP_ID_ESP32S3 ||
      appMagic != ESP_APP_DESC_MAGIC_WORD) return false;
  const uint8_t* identity = prefix + GUITION_ID_OFFSET;
#ifdef FIRMWARE_IDENTITY
  return memcmp(identity, guition_firmware_identity, sizeof(FIRMWARE_IDENTITY)) == 0;
#else
  // Full WT32 releases predate the descriptor. Keep accepting those images,
  // but refuse the tagged variants for the other edition or board.
  constexpr char edition[] = "FILAMENT-HUB:";
  constexpr char guition[] = "SPOOLMANSCALE:GUITION-";
  return memcmp(identity, edition, sizeof(edition) - 1) != 0 &&
         memcmp(identity, guition, sizeof(guition) - 1) != 0;
#endif
}
