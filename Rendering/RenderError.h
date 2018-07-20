#ifndef QUERY_RENDERER_ERROR_H_
#define QUERY_RENDERER_ERROR_H_

#include <glog/logging.h>
#include <stdexcept>
#include <string>

// @TODO simon.eves
// there's an issue with Ubuntu 17.10/gcc5.5/CUDA8.0.61 which breaks std::to_string
// so for now we string-ize __LINE__ the old-fashioned way
// instances of the constructor which takes __FILE__ and __LINE__ must be changed
// but there's only one so far (ColorInitializer.h) which I changed to use the
// NO_LOG version of the THROW macro
#define RENDERER_ERROR_STRINGIZE_DETAIL(x) #x
#define RENDERER_ERROR_STRINGIZE(x) RENDERER_ERROR_STRINGIZE_DETAIL(x)

namespace Rendering {

class RenderError : public std::runtime_error {
 public:
  RenderError(const std::string& details = "")
      : std::runtime_error(details), details(details) {}
  RenderError(const std::string& file,
              const std::string& lineno,
              const std::string& details)
      : std::runtime_error(file + ":" + lineno + " " + details), details(details) {}
  std::string getDetails() const { return details; }

 private:
  std::string details;
};

class OutOfGpuMemoryError : public RenderError {
 public:
  OutOfGpuMemoryError(const std::string& details = "")
      : RenderError("OutOfGpuMemoryError" + (details.length() ? ": " + details : "")) {}
};

}  // namespace Rendering

#define RUNTIME_EX_ASSERT(condition, errstr)                   \
  (condition) ? (void)0 : ([&]() {                             \
    LOG(ERROR) << errstr;                                      \
    throw ::Rendering::RenderError(                            \
        __FILE__, RENDERER_ERROR_STRINGIZE(__LINE__), errstr); \
  }())

#define RUNTIME_EX_ASSERT_NO_LOG(condition, errstr)            \
  (condition) ? (void)0 : ([&]() {                             \
    throw ::Rendering::RenderError(                            \
        __FILE__, RENDERER_ERROR_STRINGIZE(__LINE__), errstr); \
  }())

#define THROW_RUNTIME_EX(errstr) \
  LOG(ERROR) << errstr;          \
  throw ::Rendering::RenderError(__FILE__, RENDERER_ERROR_STRINGIZE(__LINE__), errstr);

#define THROW_RUNTIME_EX_NO_LOG(errstr) \
  throw ::Rendering::RenderError(__FILE__, RENDERER_ERROR_STRINGIZE(__LINE__), errstr);

#endif  // QUERY_RENDERER_ERROR_H_
