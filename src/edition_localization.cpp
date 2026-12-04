#ifdef FILAMENT_HUB_U1
#include "lang.h"

#include <cstring>

namespace {
struct Message { const char* english; const char* polish; };
constexpr Message messages[] = {
#include "edition_polish_literals.inc"
};
}

const char* editionPolishString(int id) {
  switch (id) {
#include "edition_polish_ids.inc"
    default: return nullptr;
  }
}

const char* editionText(const char* english) {
  if (g_lang != LANG_PL || !english) return english;
  const Message* first = messages;
  const Message* last = messages + sizeof(messages) / sizeof(messages[0]);
  while (first < last) {
    const auto* middle = first + (last - first) / 2;
    const int order = strcmp(english, middle->english);
    if (!order) return middle->polish;
    if (order < 0) last = middle;
    else first = middle + 1;
  }
  return english;
}
#endif
