#include "GfxDriver/RenderLogger.h"

#include <iomanip>
#include <iostream>
#include <limits>

#include <boost/filesystem.hpp>

#include "Logger/Logger.h"

namespace render_logger {

static constexpr bool log_scope_closure = false;
static constexpr bool inject_debug_timer = false;

int g_scope_depth{0};
int g_max_scope_depth{std::numeric_limits<int>::max()};
Sink g_sink{Sink::kStdOut};

// Return last component of path
std::string filename(char const* path) {
  return boost::filesystem::path(path).filename().string();
}

void newline() {
  switch (g_sink) {
    case Sink::kStdOut:
      std::cout << std::endl;
      break;
    case Sink::kStdErr:
      std::cerr << std::endl;
    case Sink::kLogInfo:
      LOG(INFO) << std::endl;
      break;
    default:
      CHECK(false);
  }
}

void flush(std::ostringstream& os) {
  if (os.rdbuf()->in_avail() == 0) {
    return;
  }
  os << std::endl;
  switch (g_sink) {
    case Sink::kStdOut:
      std::cout << os.str();
      break;
    case Sink::kStdErr:
      std::cerr << os.str();
      break;
    case Sink::kLogInfo:
      LOG(INFO) << os.str();
      break;
    default:
      CHECK(false);
  }
  os.str("");
  os.clear();
}

Closure::~Closure() {
  g_scope_depth--;
  if constexpr (log_scope_closure) {
    RENDER_LOG() << name_ << " END";
  }
  if (g_scope_depth == 0 && g_max_scope_depth > 1) {
    // add an extra newline when exiting root scope
    newline();
  }
}

Logger::Logger() : os_{std::make_unique<std::ostringstream>()} {}

Logger::Logger(const char* file, int line, const char* name, ClosureUqPtr& closure)
    : os_{std::make_unique<std::ostringstream>()} {
  CHECK(name != nullptr) << "Scoped RenderLogger requires a name";
  indent() << name << "  " << filename(file) << ':' << line << " ";
  closure = std::make_unique<Closure>();
  if constexpr (log_scope_closure) {
    closure->name_ = name;
  }
  if constexpr (inject_debug_timer) {
    closure->debug_timer_ =
        std::make_unique<logger::DebugTimer>(logger::INFO, file, line, name);
  }
  g_scope_depth++;
}

Logger::Logger(const char* file,
               int line,
               const char* name,
               ClosureUqPtr& closure,
               const std::set<uint32_t>& gpu_set)
    : Logger(file, line, name, closure) {
  *os_ << "- gpus [";
  if (gpu_set.empty()) {
    *os_ << "empty";
  } else {
    auto first = *gpu_set.begin();
    for (auto id : gpu_set) {
      if (id != first) {
        *os_ << ' ';
      }
      *os_ << id;
    }
  }
  *os_ << "]";
}

Logger::Logger(const char* file,
               int line,
               const char* name,
               ClosureUqPtr& closure,
               uint32_t gpu_id)
    : Logger(file, line, name, closure) {
  *os_ << "- on gpu: " << gpu_id << " ";
}

Logger::~Logger() {
  flush(*os_);
}

std::ostream& Logger::get() {
  return *os_;
}

std::ostream& Logger::indent() {
  if (g_scope_depth > 0) {
    *os_ << std::left << std::setw(g_scope_depth * 2) << ' ';
  }
  return *os_;
}

int Logger::getDepth() {
  return g_scope_depth;
}
int& Logger::getMaxDepth() {
  return g_max_scope_depth;
}
Sink& Logger::getSink() {
  return g_sink;
}

}  // namespace render_logger
