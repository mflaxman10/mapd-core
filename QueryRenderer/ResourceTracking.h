#pragma once

#include <string>
#include <string_view>

namespace QueryRenderer {

std::string ResourceTrackingString(std::string_view resourceCreator,
                                   const int resourceIndex = -1);
}
