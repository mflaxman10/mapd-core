#include "GfxDriver/Resources/Types.h"

namespace gfx {

std::string to_string(const UniqueResourceId& value) {
  return std::string("Device ") + std::to_string(value.first) +
         std::string(", Resource ") + std::to_string(value.second);
}

}  // end namespace gfx

std::ostream& operator<<(std::ostream& os, const gfx::UniqueResourceId& value) {
  os << gfx::to_string(value);
  return os;
}
