#include "../src/lang.h"
#include "../src/app_config.h"
#include <cassert>
#include <cstring>
#include <string_view>

static_assert(LANG_DE == 0 && LANG_EN == 1 && LANG_FR == 2 && LANG_PL == 3);
static_assert(languageFromNvs(255) == LANG_EN);

#ifdef FILAMENT_HUB_U1
static_assert(std::string_view(FW_VERSION) == FHS_EDITION_VERSION);
static_assert(languageFromNvs(0) == LANG_EN && languageFromNvs(2) == LANG_EN);
static_assert(languageFromNvs(3) == LANG_PL);
Lang g_lang = languageFromNvs(1);

int main() {
  assert(std::strcmp(editionText("Assign"), "Assign") == 0);
  assert(std::strcmp(editionText("Decode Snapmaker NFC tag data"), "Decode Snapmaker NFC tag data") == 0);
  g_lang = languageFromNvs(3);
  assert(std::strcmp(editionText("Assign"), "Przypisz") == 0);
  assert(std::strcmp(editionPolishString(STR_CANCEL), "Anuluj") == 0);
  assert(std::strcmp(editionPolishString(STR_BRIGHT_LABEL), "\xEF\x80\xBE  Jasność") == 0);
  assert(std::strcmp(editionText("\xEF\x80\x91  Final screen off after (min.)"),
                     "\xEF\x80\x91  Końcowe wygaszenie (min.)") == 0);
  assert(std::strcmp(editionText("Decode Snapmaker NFC tag data"), "Dekoduj dane znaczników NFC Snapmaker") == 0);
  assert(std::strcmp(editionText("/api/v1/spool"), "/api/v1/spool") == 0);
}
#else
static_assert(std::string_view(FW_VERSION) == "v0.8.3");
static_assert(languageFromNvs(0) == LANG_DE && languageFromNvs(2) == LANG_FR);
static_assert(languageFromNvs(3) == LANG_EN);
int main() {}
#endif
