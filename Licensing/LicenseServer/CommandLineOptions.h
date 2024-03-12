/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace Licensing {
class CommandLineOptions {
 public:
  CommandLineOptions(int32_t argc, char** argv);

  int32_t getPort() const;
  bool isThriftLogsEnabled() const;

#ifdef ENABLE_LICENSE_TESTING
  std::optional<std::string> getTestLicensePublicKeyFilePath() const;
#endif

 private:
  void parseCommandLineArgs(int32_t argc, char** argv);

  int32_t port_;
  bool enable_thrift_logs_;
  std::string storage_path_;
  std::string config_file_path_;
#ifdef ENABLE_LICENSE_TESTING
  std::optional<std::string> license_test_public_key_path_;
#endif
};
}  // namespace Licensing
