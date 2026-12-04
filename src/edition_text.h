#pragma once

#ifdef FILAMENT_HUB_U1
const char* editionText(const char* english);
#else
inline const char* editionText(const char* english) { return english; }
#endif
