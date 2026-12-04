#pragma once

#ifdef FHS_AUDIO_GUITION
class String;
class WebServer;
void appendAudioSettings(String& html);
void audioWebRoutes(WebServer& server);
#endif
