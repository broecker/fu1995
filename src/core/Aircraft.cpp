#include "fu/Aircraft.h"

namespace fu {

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

const char *aircraftType(Aircraft aircraft) {
  switch (aircraft) {
  case Aircraft::Extra:
    return "EA-300S";
  case Aircraft::Decathlon:
    return "8KCAB";
  case Aircraft::Pitts:
    return "S-2B";
  case Aircraft::Sukhoi:
    return "SU-31";
  case Aircraft::Grob:
    return "G103";
  }
  return "?";
}

} // namespace fu
