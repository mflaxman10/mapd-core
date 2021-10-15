#pragma once

namespace gfx {

struct DeviceLimits {
  // Required
  uint32_t uniform_buffer_alignment = 0U;
  uint32_t shader_storage_buffer_alignment = 0U;
  uint64_t max_uniform_buffer_size = 0ULL;
  uint64_t max_shader_storage_buffer_size = 0ULL;

  uint32_t max_compute_workgroup_count[3] = {0U, 0U, 0U};
  uint32_t subgroup_size = 0U;

  // Mesh and Task shaders (optional)
  uint32_t max_draw_mesh_tasks_count = 0U;
  uint32_t mesh_max_output_vertices = 0U;
  uint32_t mesh_max_output_primitives = 0U;
  uint32_t mesh_max_workgroup_size = 0U;
  uint32_t mesh_max_total_memory_size = 0U;
  uint32_t mesh_output_per_vertex_granularity = 0U;
  uint32_t mesh_output_per_primitive_granularity = 0U;
  uint32_t task_max_workgroup_size = 0U;
  uint32_t task_max_output_size = 0U;
  uint32_t task_max_total_memory_size = 0U;

  inline bool areValid() const {
    return (uniform_buffer_alignment > 0U) && (shader_storage_buffer_alignment > 0U) &&
           (max_uniform_buffer_size > 0ULL) && (max_shader_storage_buffer_size > 0ULL);
  }
};

}  // namespace gfx
