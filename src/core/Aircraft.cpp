#include "fuview/Aircraft.h"

namespace fuview {

const char *aircraftName(Aircraft aircraft) {
  switch (aircraft) {
  case Aircraft::Extra:
    return "Extra 300S";
  case Aircraft::Decathlon:
    return "Bellanca Decathlon";
  case Aircraft::Pitts:
    return "Pitts S-2B";
  case Aircraft::Sukhoi:
    return "Sukhoi Su-31";
  case Aircraft::Grob:
    return "Grob G103 Twin II";
  }
  return "unknown aircraft";
}

} // namespace fuview
