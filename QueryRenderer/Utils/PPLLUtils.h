#pragma once

#include <cstdint>
#include <iomanip>
#include <ostream>
#include <string_view>
#include <variant>

#include "Logger/Logger.h"

namespace QueryRenderer {

template <std::ostream& os, int NameWidth = 25, int ValueWidth = 11, int Precision = 3>
struct FormatStatsLogStreamItem {
  using stat_value_type =
      std::variant<uint32_t, int32_t, uint64_t, int64_t, float, double, bool>;

  void operator()(const std::string_view name,
                  const stat_value_type value,
                  std::string_view suffix = "") {
    os << std::left << std::setw(NameWidth) << name << std::right
       << std::setw(ValueWidth);
    if (const auto* pvalue = std::get_if<uint32_t>(&value)) {
      os << *pvalue;
    } else if (const auto* pvalue = std::get_if<int32_t>(&value)) {
      os << *pvalue;
    } else if (const auto* pvalue = std::get_if<uint64_t>(&value)) {
      os << *pvalue;
    } else if (const auto* pvalue = std::get_if<int64_t>(&value)) {
      os << *pvalue;
    } else if (const auto* pvalue = std::get_if<float>(&value)) {
      os << std::fixed << std::setprecision(Precision) << *pvalue;
    } else if (const auto* pvalue = std::get_if<double>(&value)) {
      os << std::fixed << std::setprecision(Precision) << *pvalue;
    } else if (const auto* pvalue = std::get_if<bool>(&value)) {
      os << std::boolalpha << *pvalue;
    } else {
      CHECK(false) << "Invalid value type in FormatStreamItem";
    }
    os << suffix << "\n";
  }
};

}  // namespace QueryRenderer
