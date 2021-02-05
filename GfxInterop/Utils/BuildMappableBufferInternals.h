#pragma once

#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/InteropMapper.h"

namespace gfx {

template <typename InteropMapperImpl, typename... Args>
inline std::unique_ptr<InteropMapper> build_mappable_buffer_internals(
    ResourceManager& resource_mgr,
    std::string_view resource_tracking_string,
    // NOTE: passing create_info by value to make a copy as we'll make modifications
    // to it here. For instance, the access_type/access_freq can vary depending on the
    // interop type.
    BufferCreateInfo create_info,
    Args&&... args) {
  InteropMapperImpl::modifySourceBufferCreateInfo(create_info);
  return std::make_unique<InteropMapperImpl>(
      resource_mgr.createBuffer(resource_tracking_string, create_info),
      std::forward<Args>(args)...);
}

}  // namespace gfx
