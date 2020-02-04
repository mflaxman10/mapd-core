#include "GfxDriver/Resources/Types.h"

namespace GfxDriver {

std::string to_string(const UniqueResourceId& value) {
  return std::string("Device ") + std::to_string(value.first) +
         std::string(", Resource ") + std::to_string(value.second);
}

}  // end namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::UniqueResourceId& value) {
  os << GfxDriver::to_string(value);
  return os;
}
