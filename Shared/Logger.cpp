/*
 * Copyright 2019 OmniSci, Inc.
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

#ifndef __CUDACC__

#include "Logger.h"
#include <boost/algorithm/string.hpp>
#include <cstdlib>
#include <iostream>
#include <regex>

namespace logger {

// Must match enum Severity in Logger.h.
std::array<std::string, NLEVELS> const Severities{"DEBUG4",
                                                  "DEBUG3",
                                                  "DEBUG2",
                                                  "DEBUG1",
                                                  "INFO",
                                                  "WARNING",
                                                  "ERROR",
                                                  "FATAL"};

BOOST_LOG_ATTRIBUTE_KEYWORD(process_id, "ProcessID", attr::current_process_id::value_type)
BOOST_LOG_ATTRIBUTE_KEYWORD(severity, "Severity", Severity)

LogOptions::LogOptions(char const* const argv0) : options_("Logging") {
  // Log file base_name matches name of program.
  std::string const base_name = argv0 == nullptr
                                    ? std::string("omnisci_server")
                                    : boost::filesystem::path(argv0).filename().string();
  file_name_pattern_ = base_name + file_name_pattern_;
  symlink_ = base_name + symlink_;
  // Filter out DEBUG[1-4] severities for general user
  std::string const severities = boost::algorithm::join_if(Severities, " ", [](auto& s) {
    return !boost::algorithm::starts_with(s, "DEBUG");
  });
  options_.add_options()(
      "log-directory",
      po::value<boost::filesystem::path>(&log_dir_)->default_value(log_dir_),
      "Logging directory. May be relative to data directory, or absolute.");
  options_.add_options()(
      "log-file-name",
      po::value<std::string>(&file_name_pattern_)->default_value(file_name_pattern_),
      "Log file name relative to log-directory.");
  options_.add_options()("log-symlink",
                         po::value<std::string>(&symlink_)->default_value(symlink_),
                         "Symlink to active log.");
  options_.add_options()("log-severity",
                         po::value<Severity>(&severity_)->default_value(severity_),
                         ("Log to file severity level: " + severities).c_str());
  options_.add_options()(
      "log-severity-clog",
      po::value<Severity>(&severity_clog_)->default_value(severity_clog_),
      ("Log to console severity level: " + severities).c_str());
  options_.add_options()("log-auto-flush",
                         po::value<bool>(&auto_flush_)->default_value(auto_flush_),
                         "Flush logging buffer to file after each message.");
  options_.add_options()(
      "log-synchronous",
      po::value<bool>(&synchronous_)->default_value(synchronous_),
      "Log synchronously with running process, instead of from a separate thread.");
  options_.add_options()("log-max-files",
                         po::value<size_t>(&max_files_)->default_value(max_files_),
                         "Maximum number of log files to keep.");
  options_.add_options()(
      "log-min-free-space",
      po::value<size_t>(&min_free_space_)->default_value(20 << 20),
      "Minimum number of bytes left on device before oldest log files are deleted.");
  options_.add_options()("log-rotate-daily",
                         po::value<bool>(&rotate_daily_)->default_value(true),
                         "Start new log files at midnight.");
  options_.add_options()("log-rotation-size",
                         po::value<size_t>(&rotation_size_)->default_value(10 << 20),
                         "Maximum file size in bytes before new log files are started.");
}

boost::filesystem::path LogOptions::full_log_dir() const {
  if (log_dir_.has_root_directory()) {
    return log_dir_;
  } else {
    return base_path_ / log_dir_;
  }
}

po::options_description const& LogOptions::get_options() const {
  return options_;
}

// Typical usage calls either get_options() or parse_command_line() but not both.
void LogOptions::parse_command_line(int argc, char const* const* argv) {
  po::variables_map vm;
  po::store(
      po::command_line_parser(argc, argv).options(options_).allow_unregistered().run(),
      vm);
  po::notify(vm);  // Sets LogOptions member variables.
}

// Must be called before init() to take effect.
void LogOptions::set_base_path(std::string const& base_path) {
  base_path_ = base_path;
}

std::string replace_braces(std::string const& str, Severity const level) {
  constexpr std::regex::flag_type flags = std::regex::ECMAScript | std::regex::optimize;
  static std::regex const regex(R"(\{SEVERITY\})", flags);
  return std::regex_replace(str, regex, Severities[level]);
}

// Print decimal value for process_id (14620) instead of hex (0x0000391c)
boost::log::attributes::current_process_id::value_type::native_type get_native_process_id(
    boost::log::value_ref<boost::log::attributes::current_process_id::value_type,
                          tag::process_id> const& pid) {
  return pid ? pid->native_id() : 0;
}

template <typename SINK>
sinks::text_file_backend::open_handler_type create_or_replace_symlink(
    boost::weak_ptr<SINK> weak_ptr,
    std::string&& symlink) {
  namespace fs = boost::filesystem;
  return [weak_ptr,
          symlink = std::move(symlink)](sinks::text_file_backend::stream_type& stream) {
    if (boost::shared_ptr<SINK> sink = weak_ptr.lock()) {
      boost::system::error_code ec;
      fs::path const& file_name = sink->locked_backend()->get_current_file_name();
      fs::path const symlink_path = file_name.parent_path() / symlink;
      fs::remove(symlink_path, ec);
      if (ec) {
        stream << fs::path(__FILE__).filename().native() << ':' << __LINE__ << ' '
               << ec.message() << std::endl;
      }
      fs::create_symlink(file_name.filename(), symlink_path, ec);
      if (ec) {
        stream << fs::path(__FILE__).filename().native() << ':' << __LINE__ << ' '
               << ec.message() << std::endl;
      }
    }
  };
}

template <typename FILE_SINK>
boost::shared_ptr<FILE_SINK> make_sink(LogOptions const& log_opts,
                                       boost::filesystem::path const& full_log_dir,
                                       Severity const level) {
  auto sink = boost::make_shared<FILE_SINK>(
      keywords::file_name =
          full_log_dir / replace_braces(log_opts.file_name_pattern_, level),
      keywords::auto_flush = log_opts.auto_flush_,
      keywords::rotation_size = log_opts.rotation_size_);
  sink->set_filter(severity == level);
  sink->set_formatter(
      expr::stream << expr::format_date_time<boost::posix_time::ptime>(
                          "TimeStamp", "%Y-%m-%dT%H:%M:%S.%f")
                   << ' '
                   << boost::phoenix::bind(&get_native_process_id, process_id.or_none())
                   << ' ' << expr::smessage);
  typename FILE_SINK::locked_backend_ptr backend = sink->locked_backend();
  if (log_opts.rotate_daily_) {
    backend->set_time_based_rotation(sinks::file::rotation_at_time_point(0, 0, 0));
  }
  backend->set_file_collector(
      sinks::file::make_collector(keywords::target = full_log_dir,
                                  keywords::max_files = log_opts.max_files_,
                                  keywords::min_free_space = log_opts.min_free_space_));
  backend->set_open_handler(create_or_replace_symlink(
      boost::weak_ptr<FILE_SINK>(sink), replace_braces(log_opts.symlink_, level)));
  backend->scan_for_files();
  return sink;
}

// Pointer to function to optionally call on LOG(FATAL).
std::atomic<FatalFunc> g_fatal_func{nullptr};
std::once_flag g_fatal_func_flag;

// Log and abort().
class FatalConsoleBackend : public sinks::text_ostream_backend {
 public:
  void consume(boost::log::record_view const& rec,
               sinks::text_ostream_backend::string_type const& formatted_message) {
    sinks::text_ostream_backend::consume(rec, formatted_message);
    if (FatalFunc fatal_func = g_fatal_func.load()) {
      // set_once_fatal_func() prevents race condition.
      // Exceptions thrown by (*fatal_func)() are propagated here.
      std::call_once(g_fatal_func_flag, *fatal_func);
    }
    shutdown();
    abort();
  }
};

using ClogSink = sinks::synchronous_sink<sinks::text_ostream_backend>;
using ClogFatalSink = sinks::synchronous_sink<FatalConsoleBackend>;
using SyncSink = sinks::synchronous_sink<sinks::text_file_backend>;
using AsyncSink = sinks::asynchronous_sink<sinks::text_file_backend>;

template <typename CONSOLE_SINK>
boost::shared_ptr<CONSOLE_SINK> make_sink(LogOptions const& log_opts) {
  auto sink = boost::make_shared<CONSOLE_SINK>();
  boost::shared_ptr<std::ostream> clog(&std::clog, boost::null_deleter());
  sink->locked_backend()->add_stream(clog);
  if /* constexpr */ (std::is_same<CONSOLE_SINK, ClogFatalSink>::value) {
    sink->set_filter(severity == Severity::FATAL);
  } else {
    sink->set_filter(log_opts.severity_clog_ <= severity && severity < Severity::FATAL);
  }
  sink->set_formatter(
      expr::stream << severity << ": "
                   << expr::format_date_time<boost::posix_time::ptime>(
                          "TimeStamp", "%Y-%m-%dT%H:%M:%S.%f")
                   << ' '
                   << boost::phoenix::bind(&get_native_process_id, process_id.or_none())
                   << ' ' << expr::smessage);
  return sink;
}

void init(LogOptions const& log_opts) {
  boost::shared_ptr<boost::log::core> core = boost::log::core::get();
  // boost::log::add_common_attributes(); // LineID TimeStamp ProcessID ThreadID
  core->add_global_attribute("TimeStamp", attr::local_clock());
  core->add_global_attribute("ProcessID", attr::current_process_id());
  if (0 < log_opts.max_files_) {
    boost::filesystem::path const full_log_dir = log_opts.full_log_dir();
    bool const log_dir_was_created = boost::filesystem::create_directory(full_log_dir);
    for (int i = log_opts.severity_; i < NLEVELS; ++i) {
      Severity const level = static_cast<Severity>(i);
      if (log_opts.synchronous_) {
        core->add_sink(make_sink<SyncSink>(log_opts, full_log_dir, level));
      } else {
        core->add_sink(make_sink<AsyncSink>(log_opts, full_log_dir, level));
      }
    }
    if (log_dir_was_created) {
      LOG(INFO) << "Log directory(" << full_log_dir.native() << ") created.";
    }
  }
  core->add_sink(make_sink<ClogSink>(log_opts));
  core->add_sink(make_sink<ClogFatalSink>(log_opts));
}

void set_once_fatal_func(FatalFunc fatal_func) {
  if (g_fatal_func.exchange(fatal_func)) {
    throw std::runtime_error(
        "logger::set_once_fatal_func() should not be called more than once.");
  }
}

void shutdown() {
  boost::log::core::get()->remove_all_sinks();
}

// Used by boost::program_options when parsing enum Severity.
std::istream& operator>>(std::istream& in, Severity& sev) {
  std::string token;
  in >> token;
  auto itr = std::find(Severities.cbegin(), Severities.cend(), token);
  if (itr == Severities.cend()) {
    in.setstate(std::ios_base::failbit);
  } else {
    sev = static_cast<Severity>(itr - Severities.cbegin());
  }
  return in;
}

// Used by boost::program_options when stringifying enum Severity.
std::ostream& operator<<(std::ostream& out, Severity const& sev) {
  out << Severities[sev];
  return out;
}

}  // namespace logger

#endif  // #ifndef __CUDACC__
