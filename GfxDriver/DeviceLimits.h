#pragma once

namespace GfxDriver {

struct DeviceLimits {
  uint32_t uniform_buffer_alignment = 0U;
  uint32_t shader_storage_buffer_alignment = 0U;
  uint64_t max_uniform_buffer_size = 0ULL;
  uint64_t max_shader_storage_buffer_size = 0ULL;

  inline bool areValid() const {
    return (uniform_buffer_alignment > 0U) && (shader_storage_buffer_alignment > 0U) &&
           (max_uniform_buffer_size > 0ULL) && (max_shader_storage_buffer_size > 0ULL);
  }
};

}  // namespace GfxDriver
