#include "StringUtils.h"
#include <algorithm>

namespace QueryRenderer {

std::string makeLowerCase(const std::string& str) {
  std::string rtn(str);
  std::transform(rtn.begin(), rtn.end(), rtn.begin(), ::tolower);

  return rtn;
}

std::string makeUpperCase(const std::string& str) {
  std::string rtn(str);
  std::transform(rtn.begin(), rtn.end(), rtn.begin(), ::toupper);

  return rtn;
}

namespace {
template <typename T>
std::string container_to_str(const char startchar, const char endchar, const T& cont) {
  std::string rtn = {startchar};
  for (auto& str : cont) {
    rtn += "\"" + str + "\", ";
  }
  if (cont.size()) {
    // remove last ", "
    rtn.pop_back();
    rtn.pop_back();
  }
  rtn += endchar;
  return rtn;
}
}  // namespace

std::string to_string(const std::vector<std::string>& v) {
  return container_to_str('[', ']', v);
}

std::string to_string(const std::set<std::string>& s) {
  return container_to_str('{', '}', s);
}

}  // namespace QueryRenderer
