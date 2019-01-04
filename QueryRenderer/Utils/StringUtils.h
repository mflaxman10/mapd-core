#ifndef QUERYRENDERER_STRINGUTILS_H_
#define QUERYRENDERER_STRINGUTILS_H_

#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace QueryRenderer {

std::string makeLowerCase(const std::string& str);
std::string makeUpperCase(const std::string& str);

template <typename T>
std::string container_to_str(const T& cont,
                             const char startchar,
                             const char endchar,
                             const char* sep) {
  std::stringstream ss;
  ss << startchar;
  if (cont.size()) {
    auto itr = cont.begin();
    ss << *itr;
    while (++itr != cont.end()) {
      ss << sep << *itr;
    }
  }
  ss << endchar;
  return ss.str();
}

template <typename T>
std::string to_string(const std::vector<T>& v) {
  return container_to_str(v, '[', ']', ", ");
}

template <typename T>
std::string to_string(const std::set<T>& s) {
  return container_to_str(s, '{', '}', ", ");
}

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
