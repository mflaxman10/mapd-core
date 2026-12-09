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
#include <string>

namespace Catalog_Namespace {

struct GraphDescriptor {
  int32_t id{-1};
  std::string name;
  int32_t user_id{-1};
  std::string source_table;
  std::string source_column;
  std::string target_column;
  std::string weight_column;
  std::string options;
  int64_t edge_count{0};
  int64_t node_count{0};
  int64_t artifact_bytes{0};
  std::string artifact_path;
  int64_t creation_time{0};
};

}  // namespace Catalog_Namespace
