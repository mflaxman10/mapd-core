/*
 * Copyright 2026 HEAVY.AI, Inc.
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
#include <cstdlib>
#include <string>

// G2-B seam API — the light, heavydbTypes-free interface to the packed
// GeoArrow column contract. TableFunctionExecutionContext uses this to
// marshal cursor geo columns once at the fetch seam; the TF side
// (CuGeoArrowColumn.h) adopts the blob zero-copy. Kept separate because
// heavydbTypes.h defines a TF-side TableFunctionManager that collides
// with the QueryEngine one in executor TUs.
class RowSetMemoryOwner;
class SQLTypeInfo;

namespace cugeo_tf_detail {

// TF input format — true when CUGEO_INPUT_FORMAT=wkb (bridge decodes WKB
// instead of GeoArrow; the seam must NOT pack in that mode).
inline bool input_format_is_wkb() {
  static const bool wkb = [] {
    const char* env = std::getenv("CUGEO_INPUT_FORMAT");
    return env != nullptr && std::string(env) == "wkb";
  }();
  return wkb;
}

// Gate for the seam-side pack: enabled by default, CUGEO_PACKED_COLUMNS=0
// forces flatbuffer delivery (differential A/B escape hatch).
inline bool geoarrow_packed_columns_enabled() {
  static const bool enabled = [] {
    const char* env = std::getenv("CUGEO_PACKED_COLUMNS");
    return env == nullptr || std::string(env) != "0";
  }();
  return enabled;
}

// Marshal a flatbuffer geo column into a single packed GeoArrow blob
// allocated from `owner` (query-lifetime). Returns the blob.
const int8_t* pack_geoarrow_column(const SQLTypeInfo& ti,
                                   const int8_t* col_buf,
                                   int64_t num_rows,
                                   RowSetMemoryOwner* owner);

}  // namespace cugeo_tf_detail
