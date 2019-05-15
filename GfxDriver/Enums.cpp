#include "Enums.h"

#include <glog/logging.h>

namespace GfxDriver {

std::string to_string(const PixelFormat value) {
  switch (value) {
    case PixelFormat::kR8:
      return "R8";
    case PixelFormat::kRG8:
      return "RG8";
    case PixelFormat::kRGB8:
      return "RGB8";
    case PixelFormat::kRGBA8:
      return "RGBA8";
    case PixelFormat::kR32UI:
      return "R32UI";
    case PixelFormat::kR32I:
      return "R32I";
    case PixelFormat::kDepth24:
      return "Depth24";
    case PixelFormat::kDepth32F:
      return "Depth32F";
    case PixelFormat::kDepth24Stencil8:
      return "Depth24Stencil8";
    case PixelFormat::kDepth32FStencil8:
      return "Depth32FStencil8";
    default:
      CHECK(false);
  }
  return "";
}

std::string to_string(const BufferAccessType value) {
  switch (value) {
    case BufferAccessType::kHostVisible:
      return "Host Visible";
    case BufferAccessType::kDeviceLocal:
      return "Device Local";
  }
  return "";
}

std::string to_string(const BufferAccessFreq value) {
  switch (value) {
    case BufferAccessFreq::kStatic:
      return "Static";
    case BufferAccessFreq::kDynamic:
      return "Dynamic";
  }
  return "";
}

std::string to_string(const SamplerFilterMode value) {
  switch (value) {
    case SamplerFilterMode::kNearest:
      return "Nearest";
    case SamplerFilterMode::kLinear:
      return "Linear";
  }
  return "";
}

std::string to_string(const SamplerMipmapMode value) {
  switch (value) {
    case SamplerMipmapMode::kNearest:
      return "Nearest";
    case SamplerMipmapMode::kLinear:
      return "Linear";
  }
  return "";
}

std::string to_string(const SamplerWrapMode value) {
  switch (value) {
    case SamplerWrapMode::kRepeat:
      return "Repeat";
    case SamplerWrapMode::kMirrorRepeat:
      return "Mirror Repeat";
    case SamplerWrapMode::kClampEdge:
      return "Clamp Edge";
    case SamplerWrapMode::kClampBorder:
      return "Clamp Border";
    default:
      CHECK(false);
  }
  return "";
}

}  // namespace GfxDriver

std::ostream& operator<<(std::ostream& os, const GfxDriver::PixelFormat value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAccessType value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::BufferAccessFreq value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerFilterMode value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerMipmapMode value) {
  os << GfxDriver::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const GfxDriver::SamplerWrapMode value) {
  os << GfxDriver::to_string(value);
  return os;
}
