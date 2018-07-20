#ifndef QUERYRENDERER_STRINGUTILS_H_
#define QUERYRENDERER_STRINGUTILS_H_

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace QueryRenderer {

std::string makeLowerCase(const std::string& str);
std::string makeUpperCase(const std::string& str);
std::string to_string(const std::vector<std::string>& v);
std::string to_string(const std::set<std::string>& s);

template <typename EnumType>
std::string enum_to_string(const EnumType start,
                           const EnumType end,
                           std::function<std::string(const EnumType)> tostr_func,
                           std::function<bool(const EnumType)> cond_func = nullptr) {
  std::string rtn = "[";
  if (!cond_func) {
    for (auto i = static_cast<int>(start); i < static_cast<int>(end); ++i) {
      rtn += "\"" + tostr_func(static_cast<EnumType>(i)) + "\", ";
    }
  } else {
    for (auto i = static_cast<int>(start); i < static_cast<int>(end); ++i) {
      auto enumval = static_cast<EnumType>(i);
      if (cond_func(enumval)) {
        rtn += "\"" + tostr_func(enumval) + "\", ";
      }
    }
  }
  if (rtn.size() > 1) {
    // remove last ", "
    rtn.pop_back();
    rtn.pop_back();
  }
  rtn += "]";
  return rtn;
}
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_STRINGUTILS_H_
