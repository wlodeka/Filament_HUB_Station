#pragma once

#include <stdint.h>

namespace U1 {

enum class RfidFault : uint8_t { None, Timeout, Http, Transport, Parse, Field, Configuration };

constexpr int rfidBodyTimeout = -205;
constexpr int rfidBodyInterrupted = -206;
constexpr int rfidHeaderTimeout = -11;
constexpr uint32_t klipperRetryMs = 1200;

inline RfidFault rfidReadFault(int code) {
  if (code == 200) return RfidFault::None;
  if (code == rfidHeaderTimeout || code == rfidBodyTimeout || code == 408 || code == 504)
    return RfidFault::Timeout;
  if (code > 0) return RfidFault::Http;
  if (code == -201 || code == -202) return RfidFault::Parse;
  return RfidFault::Transport;
}

inline bool retryKlipperRead(int code) {
  const auto fault = rfidReadFault(code);
  return fault == RfidFault::Timeout || fault == RfidFault::Transport ||
         code == 429 || (code >= 500 && code <= 599);
}

inline bool klipperRetryDue(bool pending, uint32_t now, uint32_t externalAt,
                            uint32_t checkedAt, uint32_t lifetime) {
  return pending && now - externalAt < lifetime && now - checkedAt >= klipperRetryMs;
}

} // namespace U1
