#include "Enums.h"

namespace GfxDriver {

std::string to_string(const PixelFormat value) {
  switch (value) {
    case PixelFormat::R8:
      return "R8";
    case PixelFormat::RG8:
      return "RG8";
    case PixelFormat::RGB8:
      return "RGB8";
    case PixelFormat::RGBA8:
      return "RGBA8";
    case PixelFormat::R32UI:
      return "R32UI";
    case PixelFormat::R32I:
      return "R32I";
    case PixelFormat::Depth24:
      return "Depth24";
    case PixelFormat::Depth32F:
      return "Depth32F";
    case PixelFormat::Depth24Stencil8:
      return "Depth24Stencil8";
    case PixelFormat::Depth32FStencil8:
      return "Depth32FStencil8";
  }
  return "";
}

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::PixelFormat value) {
  os << GfxDriver::to_string(value);
  return os;
}
