#ifndef QUERYRENDERER_UTILITIES_H_
#define QUERYRENDERER_UTILITIES_H_

#include <chrono>
#include <string>

#include "Shared/measure.h"

namespace QueryRenderer {

std::chrono::milliseconds getCurrentTimeMS();

std::string makeLowerCase(const std::string& str);
std::string makeUpperCase(const std::string& str);
}

#if defined(ENABLE_RENDERER_PROFILING)
#define START_RENDERER_TIMER(name) auto name = timer_start()
#define STOP_RENDERER_TIMER(name, renderer, loglevel, prefix)                                                          \
  if (renderer)                                                                                                        \
    ((::Rendering::GL::GLRenderer*)renderer)->finish();                                                                \
  LOG(loglevel) << "RENDERER TIMER: " << prefix << " "                                                                 \
                << float(timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(name)) / 1000.0f \
                << "ms";
#else
#define START_RENDERER_TIMER(name)
#define STOP_RENDERER_TIMER(name, renderer, loglevel, prefix)
#endif

#endif  // QUERYRENDERER_UTILITIES_H_
