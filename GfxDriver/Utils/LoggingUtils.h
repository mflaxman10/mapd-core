#pragma once

#include <cstdint>
#include <ostream>
#include <string_view>
#include <variant>

#include "Logger/Logger.h"

namespace gfx {

class StreamStatFormatter {
 public:
  explicit StreamStatFormatter(std::ostream& os,
                               int name_width = 25,
                               int value_width = 11,
                               int precision = 3);
  using stat_value_type =
      std::variant<uint32_t, int32_t, uint64_t, int64_t, float, double, bool>;

  void operator()(const std::string_view name,
                  const stat_value_type value,
                  std::string_view suffix = "");

  std::ostream& operator<<(const std::string& s);

  void memory_stat(const std::string_view name, uint64_t bytes);

 private:
  std::ostream& os_;
  int name_width_;
  int value_width_;
  int precision_;
};

void pretty_print_bytes(std::ostream& os, uint64_t bytes, int precision = 3);

}  // namespace gfx
