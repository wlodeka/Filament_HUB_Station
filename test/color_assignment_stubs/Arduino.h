#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

class Stream;
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
inline void portENTER_CRITICAL(portMUX_TYPE*) {}
inline void portEXIT_CRITICAL(portMUX_TYPE*) {}
unsigned long millis();

class String : public std::string {
 public:
  using std::string::string;
  String() = default;
  String(const std::string& value) : std::string(value) {}
  String(int value) : std::string(std::to_string(value)) {}
  String(unsigned value) : std::string(std::to_string(value)) {}
  String(float value, int digits) {
    char buffer[48];
    std::snprintf(buffer,sizeof buffer,"%.*f",digits,value);
    assign(buffer);
  }
  void trim() {
    const auto first=find_first_not_of(" \t\r\n");
    if (first==npos) { clear(); return; }
    assign(substr(first,find_last_not_of(" \t\r\n")-first+1));
  }
  bool startsWith(const char* prefix) const { return find(prefix)==0; }
  bool startsWith(const String& prefix) const { return startsWith(prefix.c_str()); }
  size_t write(uint8_t byte) { push_back(char(byte)); return 1; }
  size_t write(const uint8_t* bytes,size_t length) {
    append(reinterpret_cast<const char*>(bytes),length);
    return length;
  }
  friend String operator+(const String& a,const String& b) {
    return a + static_cast<const std::string&>(b);
  }
  friend String operator+(const String& a,const std::string& b) {
    return static_cast<const std::string&>(a) + b;
  }
  friend String operator+(const String& a,const char* b) {
    return static_cast<const std::string&>(a) + b;
  }
};
#ifdef _MSC_VER
#define strcasecmp _stricmp
#endif
