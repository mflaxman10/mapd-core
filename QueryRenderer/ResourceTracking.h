#pragma once

#include <string>
#include <string_view>

namespace QueryRenderer {

std::string ResourceTrackingString(std::string_view resource_creator,
                                   const int resource_index = -1);
}
