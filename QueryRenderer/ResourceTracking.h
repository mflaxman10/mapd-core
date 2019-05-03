#ifndef _QUERYRENDERER_RESOURCE_TRACKING_H_
#define _QUERYRENDERER_RESOURCE_TRACKING_H_

#include <string>

namespace QueryRenderer {

std::string ResourceTrackingString(const std::string& resourceCreator,
                                   const int resourceIndex = -1);
}

#endif  // _QUERYRENDERER_RESOURCE_TRACKING_H_
