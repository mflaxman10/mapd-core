/*
 * Copyright 2023 HEAVY.AI, Inc.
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

#include <string>

#include "Logger/Logger.h"

namespace {

inline std::string quoted_identifier(const std::string& dsn,
                                     const std::string& identifier) {
  if (dsn ==
      "bigquery") {  // BigQuery uses a different set of quotes for quoted identifiers
    return "`" + identifier + "`";
  }
  return "\"" + identifier + "\"";
}

inline bool is_quoted_identifier(const std::string& identifier) {
  if ((identifier[0] == '"' && identifier[identifier.length() - 1] == '"') ||
      (identifier[0] == '`' && identifier[identifier.length() - 1] == '`')) {
    return true;
  }
  return false;
}

inline std::string strip_quoted_identifier(const std::string& identifier) {
  CHECK_GE(identifier.length(), 3UL);
  auto new_name =
      identifier.substr(1, identifier.length() - 2);  // remove quotes for comparison
  return new_name;
}

}  // namespace
