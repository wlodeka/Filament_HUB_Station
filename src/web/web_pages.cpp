#include "web/web_pages.h"

#include "web/web_access.h"
#include "ui/signature.h"

// Every page the device serves, in the order the tab strip shows them.
//
// Adding a page is two lines here plus its own file under pages/. Nothing is
// keyed by index, so nothing needs to be kept in step by hand - which is what
// went wrong with the two tab tables this replaces.
extern const WebPage PAGE_STATUS;
extern const WebPage PAGE_FIRMWARE;
extern const WebPage PAGE_LOGS;
extern const WebPage PAGE_DRYING;
extern const WebPage PAGE_BACKEND;
extern const WebPage PAGE_CONFIG;
extern const WebPage PAGE_TAGS;
extern const WebPage PAGE_PRINTER;
extern const WebPage PAGE_LABEL;
#if !FHS_SIGNATURE_ENABLED
extern const WebPage PAGE_THEME;
#endif
extern const WebPage PAGE_U1;
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
extern const WebPage PAGE_COLOR;
extern const WebPage PAGE_BACKUP;
#endif
#ifdef FILAMENT_HUB_U1
extern const WebPage PAGE_EDITION_SPOOL;
extern const WebPage PAGE_EDITION_NFC;
#endif

const WebPage* const WEB_PAGES[] = {
  &PAGE_STATUS,
  &PAGE_BACKEND,
  &PAGE_DRYING,
  &PAGE_TAGS,
#ifdef FILAMENT_HUB_U1
  &PAGE_EDITION_SPOOL,
  &PAGE_EDITION_NFC,
#endif
#ifndef FILAMENT_HUB_U1
  &PAGE_PRINTER,
#endif
  &PAGE_U1,
#if defined(FILAMENT_HUB_U1) && defined(SPOOLMANSCALE_GUITION)
  &PAGE_COLOR,
#endif
#ifndef FILAMENT_HUB_U1
  &PAGE_LABEL,
#endif
  &PAGE_CONFIG,
#if !FHS_SIGNATURE_ENABLED
  &PAGE_THEME,
#endif
  &PAGE_LOGS,
#if FHS_SIGNATURE_ENABLED
  &PAGE_BACKUP,
#endif
  &PAGE_FIRMWARE,
};

const size_t WEB_PAGE_COUNT = sizeof(WEB_PAGES) / sizeof(WEB_PAGES[0]);

const char* webPageLabel(const WebPage &p) { return p.label(); }

bool webPageVisible(const WebPage &p) {
  if (p.applies && !p.applies()) return false;
  return webGateOpen(p.gate);
}
