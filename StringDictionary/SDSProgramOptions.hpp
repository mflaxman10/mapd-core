/*
 * Copyright 2022 HEAVY.AI, Inc.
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

#include "Logger/Logger.h"

#include <boost/program_options.hpp>

#include <fstream>
#include <string>

extern bool g_sds_cache_string_hash;
extern bool g_enable_thrift_logs;

struct SDSProgramOptions {
  int port = 6277;
  std::string base_path = "";
  std::string config_file = "mapd-sds.conf";
  std::string ssl_cert_file = "";
  std::string ssl_key_file = "";
  SDSProgramOptions(int argc, char** argv) : argc_(argc), argv_(argv) {
    parse_command_line();
  }

  void parse_command_line();

 private:
  int argc_;
  char** argv_;
};

void SDSProgramOptions::parse_command_line() {
  namespace po = boost::program_options;

  po::options_description desc("Options");
  desc.add_options()(
      "config", po::value<std::string>(&config_file), "Path to mapd-sds.conf");
  desc.add_options()(
      "path", po::value<std::string>(&base_path), "Base path for dictionary storage");
  desc.add_options()("port", po::value<int>(&port)->default_value(port), "Port number");
  desc.add_options()("cache-string-hash",
                     po::value<bool>(&g_sds_cache_string_hash)
                         ->default_value(g_sds_cache_string_hash)
                         ->implicit_value(true),
                     "Enable chache to store hashes in string dictionary server");
  desc.add_options()("ssl-cert",
                     po::value<std::string>(&ssl_cert_file)->default_value(ssl_cert_file),
                     "SSL Validated public certficate.");
  desc.add_options()("ssl-private-key",
                     po::value<std::string>(&ssl_key_file)->default_value(ssl_key_file),
                     "SSL private key file.");
  desc.add_options()("enable-thrift-logs",
                     po::value<bool>(&g_enable_thrift_logs)
                         ->default_value(g_enable_thrift_logs)
                         ->implicit_value(true),
                     "Enable writing messages directly from thrift to stdout/stderr.");

  logger::LogOptions log_options(argv_[0]);
  desc.add(log_options.get_options());

  po::variables_map vm;

  po::store(po::command_line_parser(argc_, argv_).options(desc).run(), vm);
  po::notify(vm);
  if (vm.count("config")) {
    std::ifstream settings_file(config_file);
    po::store(po::parse_config_file(settings_file, desc, true), vm);
    po::notify(vm);
    settings_file.close();
  }

  if (!vm.count("path")) {
    std::cerr << "Base path for dictionary storage required, option --path" << std::endl;
    exit(1);
  }

  boost::algorithm::trim_if(base_path, boost::is_any_of("\"'"));
  if (!boost::filesystem::exists(base_path)) {
    std::cerr << "Base path for dictionary storage does not exist: " << base_path
              << std::endl;
    exit(1);
  }
  log_options.set_base_path(base_path);
  logger::init(log_options);
  if (!ssl_cert_file.empty()) {
    boost::algorithm::trim_if(ssl_cert_file, boost::is_any_of("\"'"));
    if (!boost::filesystem::exists(ssl_cert_file)) {
      LOG(FATAL) << "Path for ssl certificate file does not exist: " << ssl_cert_file;
    }
  }

  if (!ssl_key_file.empty()) {
    boost::algorithm::trim_if(ssl_key_file, boost::is_any_of("\"'"));
    if (!boost::filesystem::exists(ssl_key_file)) {
      LOG(FATAL) << "Path for ssl private key does not exist: " << ssl_key_file;
    }
  }
}
