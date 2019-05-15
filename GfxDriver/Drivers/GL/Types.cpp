#include "Types.h"
#include "MapDGL.h"
#include "Resources/Enums.h"

#include <glbinding/gl/functions.h>

namespace GfxDriver {

namespace GL {

std::string to_string(const UniqueResourceId& id) {
  return "<Renderer id: " + std::to_string(id.first) +
         ", Resource id: " + std::to_string(id.second) + ">";
}

}  // namespace GL

}  // namespace GfxDriver
