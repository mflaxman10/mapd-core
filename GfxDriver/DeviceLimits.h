#pragma once

#include <algorithm>
#include <cstdint>

namespace gfx {

struct DeviceLimits {
  // Required
  uint32_t uniform_buffer_alignment = 0U;
  uint32_t shader_storage_buffer_alignment = 0U;
  uint64_t max_uniform_buffer_size = 0ULL;
  uint64_t max_shader_storage_buffer_size = 0ULL;

  uint32_t max_compute_workgroup_count[3] = {0U, 0U, 0U};
  uint32_t subgroup_size = 0U;
  uint32_t max_compute_shared_memory_size = 0U;

  uint32_t max_framebuffer_width = 0U;
  uint32_t max_framebuffer_height = 0U;

  // Raytracing (optional)
  uint32_t shader_group_handle_size = 0U;
  uint32_t shader_group_handle_alignment = 0U;
  uint32_t shader_group_base_alignment = 0U;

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
           (max_uniform_buffer_size > 0ULL) && (max_shader_storage_buffer_size > 0ULL) &&
           (max_compute_shared_memory_size > 0U) && (max_framebuffer_width > 0U) &&
           (max_framebuffer_height > 0U);
  }

  inline void combine(const DeviceLimits& other) {
    uniform_buffer_alignment =
        std::max(uniform_buffer_alignment, other.uniform_buffer_alignment);
    shader_storage_buffer_alignment =
        std::max(shader_storage_buffer_alignment, other.shader_storage_buffer_alignment);
    max_uniform_buffer_size =
        std::min(max_uniform_buffer_size, other.max_uniform_buffer_size);
    max_shader_storage_buffer_size =
        std::min(max_shader_storage_buffer_size, other.max_shader_storage_buffer_size);

    for (int i = 0; i < 3; ++i) {
      max_compute_workgroup_count[i] =
          std::min(max_compute_workgroup_count[i], other.max_compute_workgroup_count[i]);
    }
    subgroup_size = std::min(subgroup_size, other.subgroup_size);
    max_compute_shared_memory_size =
        std::min(max_compute_shared_memory_size, other.max_compute_shared_memory_size);

    max_framebuffer_width = std::min(max_framebuffer_width, other.max_framebuffer_width);
    max_framebuffer_height =
        std::min(max_framebuffer_height, other.max_framebuffer_height);

    max_draw_mesh_tasks_count =
        std::min(max_draw_mesh_tasks_count, other.max_draw_mesh_tasks_count);
    mesh_max_output_vertices =
        std::min(mesh_max_output_vertices, other.mesh_max_output_vertices);
    mesh_max_output_primitives =
        std::min(mesh_max_output_primitives, other.mesh_max_output_primitives);
    mesh_max_workgroup_size =
        std::min(mesh_max_workgroup_size, other.mesh_max_workgroup_size);
    mesh_max_total_memory_size =
        std::min(mesh_max_total_memory_size, other.mesh_max_total_memory_size);

    // use max for granularity to ensure maximized memory calculation
    mesh_output_per_vertex_granularity = std::max(
        mesh_output_per_vertex_granularity, other.mesh_output_per_vertex_granularity);
    mesh_output_per_primitive_granularity =
        std::max(mesh_output_per_primitive_granularity,
                 other.mesh_output_per_primitive_granularity);

    task_max_workgroup_size =
        std::min(task_max_workgroup_size, other.task_max_workgroup_size);
    task_max_output_size = std::min(task_max_output_size, other.task_max_output_size);
    task_max_total_memory_size =
        std::min(task_max_total_memory_size, other.task_max_total_memory_size);
  }
};

}  // namespace gfx
