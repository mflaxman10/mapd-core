/*
 * Copyright 2022 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <cstdint>

namespace gfx {

struct IndirectDrawVertexData {
  uint32_t vertex_count;
  uint32_t instance_count;
  uint32_t first_vertex;
  uint32_t first_instance;

  IndirectDrawVertexData()
      : vertex_count{0}, instance_count{0}, first_vertex{0}, first_instance{0} {}

  IndirectDrawVertexData(const uint32_t vertex_count,
                         const uint32_t instance_count = 1,
                         const uint32_t first_vertex = 0,
                         const uint32_t first_instance = 0)
      : vertex_count{vertex_count}
      , instance_count{instance_count}
      , first_vertex{first_vertex}
      , first_instance{first_instance} {}
};

struct IndirectDrawIndexData {
  uint32_t index_count;
  uint32_t instance_count;
  uint32_t first_index;
  uint32_t vertex_offset;
  uint32_t first_instance;

  IndirectDrawIndexData()
      : index_count{0}
      , instance_count{0}
      , first_index{0}
      , vertex_offset{0}
      , first_instance{0} {}

  IndirectDrawIndexData(const uint32_t index_count,
                        const uint32_t instance_count = 1,
                        const uint32_t first_index = 0,
                        const uint32_t vertex_offset = 0,
                        const uint32_t first_instance = 0)
      : index_count{index_count}
      , instance_count{instance_count}
      , first_index{first_index}
      , vertex_offset{vertex_offset}
      , first_instance{first_instance} {}
};

}  // namespace gfx
