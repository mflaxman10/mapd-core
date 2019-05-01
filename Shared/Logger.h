/*
 * Copyright (c) 2019 OmniSci, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * @file    Logger.h
 * @author  Matt Pulver <matt.pulver@omnisci.com>
 * @description Use Boost.Log to uniformly log data in a form consumable by SQL COPY.
 *
 * Usage:
   - Hold the LogOptions somewhere. E.g. in class MapDServer:
      - logger::LogOptions log_options_;
   - logger::LogOptions constructor requires argv[0].
     The log file base_name is same as the program name.
   - When initializing the boost::program_options, add it:
      - help_desc.add(log_options_.get_options());
     where help_desc is a boost::program_options::options_description.
     This will cause the Logging options to show with --help,
     and get parsed from the command line or config file.
   - Call log_options_.set_base_path(data_path) if log directory
     is a relative path, which is usually aquired by a parent class.
   - On program startup before logging anything, call
      - logger::init(log_options_);
   - Now from anywhere in the program you can call:
      - LOG(INFO) << "Nice query!";
      - LOG(DEBUG4) << "x = " << x;
      - CHECK(condition);
     Newlines are automatically appended.
     If you add one, it will result in a blank line.
 */

#ifndef SHARED_LOGGER_H
#define SHARED_LOGGER_H

#ifndef __CUDACC__

#include <boost/filesystem.hpp>
#include <boost/log/common.hpp>
#include <boost/log/expressions.hpp>
#include <boost/log/sinks.hpp>
#include <boost/log/sources/global_logger_storage.hpp>
#include <boost/log/sources/logger.hpp>
#include <boost/log/sources/severity_feature.hpp>
#include <boost/log/support/date_time.hpp>
#include <boost/log/utility/setup.hpp>
#include <boost/phoenix.hpp>
#include <boost/program_options.hpp>

#include <atomic>
#include <mutex>

#endif

#include <sstream>

namespace logger {

// Must match std::array<std::string,NLEVELS> Severities in Logger.cpp.
enum Severity {
  DEBUG4 = 0,
  DEBUG3,
  DEBUG2,
  DEBUG1,
  INFO,
  WARNING,
  ERROR,
  FATAL,
  NLEVELS  // number of levels
};

#ifndef __CUDACC__

namespace attr = boost::log::attributes;
namespace expr = boost::log::expressions;
namespace keywords = boost::log::keywords;
namespace sinks = boost::log::sinks;
namespace sources = boost::log::sources;
namespace po = boost::program_options;

// Filled by boost::program_options
class LogOptions {
  std::string base_path_{"."};  // ignored if log_dir_ is absolute.
  po::options_description options_;

 public:
  // Initialize to default values
  boost::filesystem::path log_dir_{"omnisci_log"};
  // file_name_pattern and symlink are prepended with base_name.
  std::string file_name_pattern_{".{SEVERITY}.%Y%m%d-%H%M%S.log"};
  std::string symlink_{".{SEVERITY}.log"};
  Severity severity_{Severity::INFO};
  Severity severity_clog_{Severity::WARNING};
  bool auto_flush_{true};
  bool synchronous_{true};
  size_t max_files_{100};
  size_t min_free_space_{20 << 20};
  bool rotate_daily_{true};
  size_t rotation_size_{10 << 20};

  LogOptions(char const* const argv0);
  boost::filesystem::path full_log_dir() const;
  po::options_description const& get_options() const;
  void parse_command_line(int, char const* const*);
  void set_base_path(std::string const& base_path);
};

// Execute once in main() to initialize boost loggers.
void init(LogOptions const&);

// Flush all sinks. Not necessary if global destructors are allowed to run.
void shutdown();

// Optional pointer to function to call on LOG(FATAL).
typedef void (*FatalFunc)();
void set_once_fatal_func(FatalFunc);

using logger_t = boost::log::sources::severity_logger_mt<logger::Severity>;

BOOST_LOG_INLINE_GLOBAL_LOGGER_DEFAULT(g_logger, logger_t)

#define LOG(severity)                                      \
  BOOST_LOG_SEV(logger::g_logger::get(), logger::severity) \
      << boost::filesystem::path(__FILE__).filename().native() << ':' << __LINE__ << ' '

#define CHECK(condition) LOG_IF(FATAL, !(condition)) << "Check failed: " #condition " "

#define CHECK_OP(x, y, op)                                              \
  if (logger::CheckOp<op> check_op = logger::CheckOp<op>(x, y, #x, #y)) \
  LOG(FATAL) << check_op.ss_.rdbuf()

#define CHECK_EQ(x, y) CHECK_OP(x, y, logger::Op::EQ)
#define CHECK_NE(x, y) CHECK_OP(x, y, logger::Op::NE)
#define CHECK_LT(x, y) CHECK_OP(x, y, logger::Op::LT)
#define CHECK_LE(x, y) CHECK_OP(x, y, logger::Op::LE)
#define CHECK_GT(x, y) CHECK_OP(x, y, logger::Op::GT)
#define CHECK_GE(x, y) CHECK_OP(x, y, logger::Op::GE)

#define UNREACHABLE() LOG(FATAL) << "UNREACHABLE "

#else  // __CUDACC__

// Provided for backward compatibility to allow code to compile.
// No logging is actually done, since cuda code should not log.
template <Severity severity>
class NullLogger {
 public:
  NullLogger() {
    if /* constexpr */ (severity == Severity::FATAL)
      abort();
  }
  template <typename T>
#ifndef SUPPRESS_NULL_LOGGER_DEPRECATION_WARNINGS
  [[deprecated]]
#endif
  // If you are here because of a deprecation warning, that is because the code is
  // attempting to log something in cuda (e.g. CHECK macros). It should probably be
  // fixed there.
  NullLogger&
  operator<<(const T&) {
    return *this;
  }
};

#define LOG(severity) logger::NullLogger<logger::severity>()

#define CHECK(condition) LOG_IF(FATAL, !(condition))

#define CHECK_EQ(x, y) CHECK((x) == (y))
#define CHECK_NE(x, y) CHECK((x) != (y))
#define CHECK_LT(x, y) CHECK((x) < (y))
#define CHECK_LE(x, y) CHECK((x) <= (y))
#define CHECK_GT(x, y) CHECK((x) > (y))
#define CHECK_GE(x, y) CHECK((x) >= (y))

#define UNREACHABLE() LOG(FATAL)

#endif  // __CUDACC__

#define LOG_IF(severity, condition) \
  if (condition)                    \
  LOG(severity)

#define VLOG(n) LOG(DEBUG##n)

enum class Op { EQ, NE, LT, LE, GT, GE };

template <Op op>
struct CheckOp {
  bool const result_;
  std::stringstream ss_;
  template <typename X, typename Y>
  CheckOp(X const& x, Y const& y, char const* xstr, char const* ystr);
  inline operator bool() const { return !result_; }
};

// In C++17 these macros can be replaced with if constexpr (op == Op::EQ) ...
#define OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(OP_ENUM, OP, OP_STR)                      \
  template <>                                                                           \
  template <typename X, typename Y>                                                     \
  CheckOp<OP_ENUM>::CheckOp(X const& x, Y const& y, char const* xstr, char const* ystr) \
      : result_(x OP y) {                                                               \
    if (operator bool())                                                                \
      ss_ << "Check failed: " << xstr << OP_STR << ystr << " (" << x << OP_STR << y     \
          << ") ";                                                                      \
  }
OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(Op::EQ, ==, " == ")
OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(Op::NE, !=, " != ")
OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(Op::LT, <, " < ")
OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(Op::LE, <=, " <= ")
OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(Op::GT, >, " > ")
OMNISCI_LOGGER_CHECKOP_SPECIALIZATION(Op::GE, >=, " >= ")
#undef OMNISCI_LOGGER_CHECKOP_SPECIALIZATION

}  // namespace logger

#endif  // SHARED_LOGGER_H
