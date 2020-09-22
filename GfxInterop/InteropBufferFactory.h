#pragma once

#include <string_view>

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/InteropMappableBuffer.h"
#include "GfxInterop/InteropMappedBuffer.h"

namespace gfx {

enum class InteropType { kHostDevice, kExternalProprietaryApi };

struct InteropBufferFactory {
  static std::unique_ptr<InteropMappableBuffer> createInteropMappableBuffer(
      ResourceManager& resource_mgr,
      BufferType buffer_type,
      std::string_view resource_tracking_string,
      const uint64_t num_bytes,
      const InteropType interop_type);

  static void destroyInteropMappableBuffer(
      ResourceManager& resource_mgr,
      std::unique_ptr<InteropMappableBuffer> mappable_buffer);

  /**
   * This is a sink for the InteropMappableBuffer unique_ptr argument. Upon a successful
   * map, the unique_ptr will be destroyed and the new mapped state will be returned. If
   * an error is thrown during the mapping, the unique_ptr will be untouched. The
   * unique_ptr<InteropMappableBuffer> argument is a reference for stronger exception
   * safety.
   */
  [[nodiscard]] static std::unique_ptr<InteropMappedBuffer> mapBuffer(
      std::unique_ptr<InteropMappableBuffer>& mappable_buffer);

  /**
   * This is a sink for the InteropMappedBuffer unique_ptr argument. Upon a successful
   * unmap, the unique_ptr will be destroyed and a restored unmapped state will be
   * returned. If an error is thrown during the mapping, the unique_ptr will be untouched.
   * The unique_ptr<InteropMappedBuffer> argument is a reference for stronger exception
   * safety.
   */
  [[nodiscard]] static std::unique_ptr<InteropMappableBuffer> unmapBuffer(
      std::unique_ptr<InteropMappedBuffer>& mapped_buffer) noexcept;
};

}  // namespace gfx
