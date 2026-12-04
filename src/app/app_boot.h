#pragma once

bool appSetup();
void wifiConnect();
void wifiOnConnected();
#ifdef SPOOLMANSCALE_GUITION
void guitionDiagnosticsTick();
#endif
