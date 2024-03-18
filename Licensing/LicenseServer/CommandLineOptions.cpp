/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#include "CommandLineOptions.h"

#include <filesystem>
#include <fstream>

#include <boost/algorithm/string.hpp>
#include <boost/program_options.hpp>

#include "Logger/Logger.h"

static const std::string kDefaultStorageDirectoryName = "storage";

namespace Licensing {
CommandLineOptions::CommandLineOptions(int32_t argc, char** argv)
    : port_(6280)
    , enable_thrift_logs_(false)
    , storage_path_()
    , config_file_path_()
#ifdef ENABLE_LICENSE_TESTING
    , license_test_public_key_path_()
#endif
{
  parseCommandLineArgs(argc, argv);
}

void CommandLineOptions::parseCommandLineArgs(int32_t argc, char** argv) {
  namespace po = boost::program_options;

  po::options_description desc("Options");
  desc.add_options()("port",
                     po::value<int>(&port_)->default_value(port_),
                     "License server port number.");
  desc.add_options()("enable-thrift-logs",
                     po::value<bool>(&enable_thrift_logs_)
                         ->default_value(enable_thrift_logs_)
                         ->implicit_value(true),
                     "Enable writing messages directly from thrift to stdout/stderr.");
  desc.add_options()(
      "storage",
      po::value<std::string>(&storage_path_)->default_value(kDefaultStorageDirectoryName),
      "Base path for License Server storage.");
  desc.add_options()("config",
                     po::value<std::string>(&config_file_path_),
                     "Path to license server configuration file.");
#ifdef ENABLE_LICENSE_TESTING
  std::string license_test_public_key_path;
  desc.add_options()("license-test-public-key-file-path",
                     po::value<std::string>(&license_test_public_key_path),
                     "File path to the public key that will be used for testing.");
#endif

  logger::LogOptions log_options(argv[0]);
  desc.add(log_options.get_options());

  po::variables_map vm;
  po::store(po::command_line_parser(argc, argv).options(desc).run(), vm);
  po::notify(vm);

  if (vm.count("config")) {
    if (!std::filesystem::exists(config_file_path_)) {
      throw std::runtime_error("License server configuration file does not exist at " +
                               config_file_path_);
    }
    std::ifstream config_file{config_file_path_};
    po::store(po::parse_config_file(config_file, desc, false), vm);
    po::notify(vm);
    config_file.close();
  }

  // Automatically create a storage directory if one has not been specified and created.
  if (vm["storage"].defaulted() && !std::filesystem::exists(storage_path_)) {
    std::filesystem::create_directory(storage_path_);
  }

  // Remove any propagated surrounding quotes.
  boost::algorithm::trim_if(storage_path_, boost::is_any_of("\"'"));
  if (!std::filesystem::exists(storage_path_)) {
    throw std::runtime_error("License server base directory does not exist at " +
                             storage_path_);
  }
  log_options.set_base_path(storage_path_);
  logger::init(log_options);

#ifdef ENABLE_LICENSE_TESTING
  if (vm.count("license-test-public-key-file-path")) {
    LOG(INFO) << "License test public key file path set to '"
              << license_test_public_key_path << "'";
    if (!std::filesystem::exists(license_test_public_key_path)) {
      throw std::runtime_error("License test public key file path '" +
                               license_test_public_key_path + "' does not exist.");
    }
    license_test_public_key_path_ = license_test_public_key_path;
  }
#endif
  LOG(INFO) << "Port is set to " << port_;
  LOG(INFO) << "Enable Thrift logs is set to " << enable_thrift_logs_;
  LOG(INFO) << "Storage file path is set to " << storage_path_;
}

int32_t CommandLineOptions::getPort() const {
  return port_;
}

bool CommandLineOptions::isThriftLogsEnabled() const {
  return enable_thrift_logs_;
}

#ifdef ENABLE_LICENSE_TESTING
std::optional<std::string> CommandLineOptions::getTestLicensePublicKeyFilePath() const {
  return license_test_public_key_path_;
}
#endif
}  // namespace Licensing
