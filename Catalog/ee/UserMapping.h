/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#include "Catalog/ForeignServer.h"
#include "Catalog/OptionsContainer.h"

namespace foreign_storage {
struct UserMappingType {
  static constexpr char const* USER = "USER";
  static constexpr char const* PUBLIC = "PUBLIC";
};

struct UserMapping {
  int32_t id;
  int32_t user_id;
  int32_t foreign_server_id;
  std::string type;
  std::string options;

  UserMapping() {}

  UserMapping(const int32_t id,
              const int32_t user_id,
              const int32_t foreign_server_id,
              const std::string type,
              const std::string options);

  OptionsMap getUnencryptedOptions() const;

  void validate(const ForeignServer* foreign_server);

  void setOptions(const OptionsMap& options);
};
}  // namespace foreign_storage
