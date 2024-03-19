/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

/**
 * @file LicensingIntegrationTest.cpp
 * @brief Integration test suite for licensing
 *
 */

#include <algorithm>
#include <chrono>
#include <sstream>

#include <gtest/gtest.h>
#include <thrift/protocol/TBinaryProtocol.h>

#include "MapDRelease.h"
#include "Shared/StringTransform.h"
#include "Shared/SysDefinitions.h"
#include "Shared/ThriftClient.h"
#include "Tests/TestHelpers.h"
#include "Tests/ee/TestLicenseUtil.h"
#include "gen-cpp/Heavy.h"

std::string g_hostname{"localhost"};
int32_t g_tcp_port{6274};
std::string g_license_server_hostname{"localhost"};
int32_t g_license_server_port{6280};
std::string g_private_key_path;
std::string g_username{shared::kRootUsername};
std::string g_password{shared::kDefaultRootPasswd};
std::string g_database{shared::kDefaultDbName};

constexpr int64_t kDayInSeconds{24 * 60 * 60};

// Steps for running the integration tests:
// 1. Build the `heavydb`, `license_server`, and `LicensingIntegrationTest` targets using
// the `-DENABLE_LICENSING=on` and `-DENABLE_LICENSE_TESTING=on` flags.
// 2. Navigate to the build directory.
// 3. Run the start_and_run_licensing_test.sh script.
class LicensingIntegrationTest : public testing::Test {
 public:
  LicensingIntegrationTest()
      : heavydb_client_{getThriftProtocol()}, license_util_(g_private_key_path) {}

  void SetUp() override {
    // The connect Thrift API requires a valid license to be set.
    TLicenseInfo license_info;
    heavydb_client_.get_license_claims(license_info, {}, {});
    ASSERT_EQ(license_info.claims.size(), size_t(1));
    if (license_info.claims[0].empty()) {
      const auto claims = getTestLicenseClaims();
      heavydb_client_.set_license_key(
          license_info, {}, license_util_.generateLicense(claims), {});
    }
    createNewSession(session_id_);
  }

  void TearDown() override {
    for (const auto& session_id : session_ids_to_delete_) {
      try {
        heavydb_client_.disconnect(session_id);
      } catch (...) {
      }
    }
  }

  std::shared_ptr<TBinaryProtocol> getThriftProtocol() {
    auto client_connection = std::make_shared<ThriftClientConnection>();
    auto transport =
        client_connection->open_buffered_client_transport(g_hostname, g_tcp_port, {});
    transport->open();
    return std::make_shared<TBinaryProtocol>(transport);
  }

  void createNewSession(TSessionId& session_id) {
    heavydb_client_.connect(session_id, g_username, g_password, g_database);
    ASSERT_FALSE(session_id.empty());
    session_ids_to_delete_.emplace_back(session_id);
  }

  Licensing::Claims getTestLicenseClaims() {
    Licensing::Claims claims;
    claims.edition = "enterprise";
    claims.issuer = "HEAVYAI";
    claims.license_version = 2;

    const auto current_epoch = getCurrentEpoch();
    claims.not_before = current_epoch - kDayInSeconds;
    claims.remind_start = current_epoch + kDayInSeconds;
    claims.soft_exp = current_epoch + kDayInSeconds;
    claims.expires_at = current_epoch + kDayInSeconds;
    return claims;
  }

  Licensing::Claims getTestExpiredLicenseClaims() {
    auto claims = getTestLicenseClaims();
    const auto current_epoch = getCurrentEpoch();
    claims.not_before = current_epoch - (2 * kDayInSeconds);
    claims.remind_start = current_epoch - kDayInSeconds;
    claims.soft_exp = current_epoch - kDayInSeconds;
    claims.expires_at = current_epoch - kDayInSeconds;
    return claims;
  }

  Licensing::Claims getLicenseServerTestLicenseClaims() {
    auto claims = getTestLicenseClaims();
    claims.validation_type = "LICENSE_SERVER";
    claims.license_server_hostname = g_license_server_hostname;
    claims.license_server_port = g_license_server_port;
    claims.license_server_host_id = getHostId();
    return claims;
  }

  int64_t getCurrentEpoch() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
  }

  void setLicenseAndAssertException(const Licensing::Claims& claims,
                                    const std::string& error_message_substr) {
    setLicenseAndAssertException(license_util_.generateLicense(claims),
                                 error_message_substr);
  }

  void setLicenseAndAssertException(const std::string& license_token,
                                    const std::string& error_message_substr) {
    TLicenseInfo license_info;
    try {
      heavydb_client_.set_license_key(license_info, session_id_, license_token, {});
      FAIL() << "An exception should have been thrown for this test case.";
    } catch (const TDBException& e) {
      ASSERT_TRUE(e.error_msg.find(error_message_substr) != std::string::npos)
          << "Expected error message substring: " << error_message_substr
          << ", returned error message: " << e.error_msg;
    }
  }

  template <typename Lambda>
  void assertLicenseNotChangedByLambdaExecution(Lambda lambda) {
    TLicenseInfo license_info_1;
    heavydb_client_.get_license_claims(license_info_1, {}, {});
    lambda();
    TLicenseInfo license_info_2;
    heavydb_client_.get_license_claims(license_info_2, {}, {});
    assertSameLicenseClaims(license_info_1, license_info_2);
  }

  void assertSameLicenseClaims(const TLicenseInfo& license_info_1,
                               const TLicenseInfo& license_info_2) {
    ASSERT_EQ(license_info_1.claims.size(), size_t(1));
    ASSERT_EQ(license_info_1.claims.size(), license_info_2.claims.size());

    EXPECT_EQ(license_util_.getTokenPayloadAsJson(license_info_1.claims[0]),
              license_util_.getTokenPayloadAsJson(license_info_2.claims[0]));
  }

  void assertSameLicenseClaims(const std::string& license_token,
                               const TLicenseInfo& license_info) {
    ASSERT_EQ(license_info.claims.size(), size_t(1));

    EXPECT_EQ(license_util_.getTokenPayloadAsJson(license_token),
              license_util_.getTokenPayloadAsJson(license_info.claims[0]));
  }

  std::string getHostId() {
    std::vector<TServerStatus> server_status_vector;
    heavydb_client_.get_status(server_status_vector, {});
    CHECK_EQ(server_status_vector.size(), size_t(1));
    return server_status_vector[0].host_id;
  }

  std::string getInvalidHostId() {
    // Make the host ID invalid by reversing it.
    auto invalid_host_id = getHostId();
    std::reverse(invalid_host_id.begin(), invalid_host_id.end());
    return invalid_host_id;
  }

  HeavyClient heavydb_client_;
  TestLicenseUtil license_util_;
  TSessionId session_id_;
  std::vector<TSessionId> session_ids_to_delete_;
};

TEST_F(LicensingIntegrationTest, ValidLicense) {
  const auto claims = getTestLicenseClaims();
  const auto license_key = license_util_.generateLicense(claims);
  TLicenseInfo license_info;
  heavydb_client_.set_license_key(license_info, session_id_, license_key, {});
  assertSameLicenseClaims(license_key, license_info);

  TLicenseInfo license_info_2;
  heavydb_client_.get_license_claims(license_info_2, {}, {});
  assertSameLicenseClaims(license_key, license_info_2);
}

TEST_F(LicensingIntegrationTest, ExpiredLicense) {
  auto claims = getTestExpiredLicenseClaims();
  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(claims, "License error: license expired");
  });
}

TEST_F(LicensingIntegrationTest, InvalidLicenseToken) {
  const auto claims = getTestLicenseClaims();
  auto license_token = license_util_.generateLicense(claims);
  auto license_token_components = split(license_token, ".");
  ASSERT_EQ(license_token_components.size(), size_t(3));

  // Create an invalid token by swapping the encoded token header and signature.
  std::swap(license_token_components[0], license_token_components[2]);
  auto invalid_license_token = join(license_token_components, ".");

  assertLicenseNotChangedByLambdaExecution([this, &invalid_license_token] {
    setLicenseAndAssertException(invalid_license_token,
                                 "License error: Failed to parse key");
  });
}

TEST_F(LicensingIntegrationTest, UnsupportedReleaseVersion) {
  auto claims = getTestLicenseClaims();
  claims.max_release_version = "7.0.0";

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    std::stringstream ss;
    ss << "License error: Unable to upgrade to " << MAPD_VERSION_MAJOR << "."
       << MAPD_VERSION_MINOR << "." << MAPD_VERSION_PATCH
       << ". The maximum release version allowed for this license is: "
       << claims.max_release_version
       << ". Contact Customer Success for more information.";
    setLicenseAndAssertException(claims, ss.str());
  });
}

TEST_F(LicensingIntegrationTest, ValidNodeLockedLicense) {
  auto claims = getTestLicenseClaims();
  claims.validation_type = "NODE_LOCKED";
  claims.host_id = getHostId();
  ASSERT_FALSE(claims.host_id.empty());

  const auto license_key = license_util_.generateLicense(claims);
  TLicenseInfo license_info;
  heavydb_client_.set_license_key(license_info, session_id_, license_key, {});
  assertSameLicenseClaims(license_key, license_info);

  TLicenseInfo license_info_2;
  heavydb_client_.get_license_claims(license_info_2, {}, {});
  assertSameLicenseClaims(license_key, license_info_2);
}

TEST_F(LicensingIntegrationTest, InvalidNodeLockedLicense) {
  auto claims = getTestLicenseClaims();
  claims.validation_type = "NODE_LOCKED";
  claims.host_id = getInvalidHostId();
  ASSERT_FALSE(claims.host_id.empty());

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(claims,
                                 "License error: License is not valid for this machine.");
  });
}

TEST_F(LicensingIntegrationTest, NodeLockedLicenseWithoutHostId) {
  auto claims = getTestLicenseClaims();
  claims.validation_type = "NODE_LOCKED";
  claims.host_id = "";

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(
        claims,
        "License error: Invalid license. Node locked license does not have a Host ID.");
  });
}

TEST_F(LicensingIntegrationTest, UpdateWithValidLicense) {
  const auto claims = getTestLicenseClaims();
  const auto license_key = license_util_.generateLicense(claims);
  TLicenseInfo license_info;
  heavydb_client_.set_license_key(license_info, session_id_, license_key, {});
  assertSameLicenseClaims(license_key, license_info);

  TLicenseInfo license_info_2;
  heavydb_client_.get_license_claims(license_info_2, {}, {});
  assertSameLicenseClaims(license_key, license_info_2);

  // The previous set_license_key Thrift API request invalids the old session ID, so set a
  // new session ID before making another request.
  createNewSession(session_id_);

  const auto claims_2 = getTestLicenseClaims();
  const auto license_key_2 = license_util_.generateLicense(claims_2);
  TLicenseInfo license_info_3;
  heavydb_client_.set_license_key(license_info_3, session_id_, license_key_2, {});
  assertSameLicenseClaims(license_key_2, license_info_3);

  TLicenseInfo license_info_4;
  heavydb_client_.get_license_claims(license_info_4, {}, {});
  assertSameLicenseClaims(license_key_2, license_info_4);
}

TEST_F(LicensingIntegrationTest, UpdateWithInvalidLicense) {
  const auto claims = getTestLicenseClaims();
  const auto license_key = license_util_.generateLicense(claims);
  TLicenseInfo license_info;
  heavydb_client_.set_license_key(license_info, session_id_, license_key, {});
  assertSameLicenseClaims(license_key, license_info);

  TLicenseInfo license_info_2;
  heavydb_client_.get_license_claims(license_info_2, {}, {});
  assertSameLicenseClaims(license_key, license_info_2);

  // The previous set_license_key Thrift API request invalids the old session ID, so set a
  // new session ID before making another request.
  createNewSession(session_id_);

  const auto claims_2 = getTestExpiredLicenseClaims();
  assertLicenseNotChangedByLambdaExecution([this, &claims_2] {
    setLicenseAndAssertException(claims_2, "License error: license expired");
  });
}

TEST_F(LicensingIntegrationTest, MaxSessionsValidation) {
  auto claims = getTestLicenseClaims();
  constexpr int32_t num_sessions{2};
  claims.num_sessions = num_sessions;

  const auto license_key = license_util_.generateLicense(claims);
  TLicenseInfo license_info;
  heavydb_client_.set_license_key(license_info, session_id_, license_key, {});
  assertSameLicenseClaims(license_key, license_info);

  TLicenseInfo license_info_2;
  heavydb_client_.get_license_claims(license_info_2, {}, {});
  assertSameLicenseClaims(license_key, license_info_2);

  for (int32_t i = 0; i <= num_sessions; i++) {
    TSessionId session_id;
    try {
      createNewSession(session_id);
      if (i == num_sessions) {
        FAIL() << "An exception should have been thrown for this test case.";
      }
    } catch (const std::exception& e) {
      EXPECT_EQ(i, num_sessions);
      EXPECT_EQ(std::string{e.what()}, "Too many active sessions");
    }
  }
}

TEST_F(LicensingIntegrationTest, ValidLicenseServerLicense) {
  const auto claims = getLicenseServerTestLicenseClaims();
  const auto license_key = license_util_.generateLicense(claims);
  TLicenseInfo license_info;
  heavydb_client_.set_license_key(license_info, session_id_, license_key, {});
  assertSameLicenseClaims(license_key, license_info);

  TLicenseInfo license_info_2;
  heavydb_client_.get_license_claims(license_info_2, {}, {});
  assertSameLicenseClaims(license_key, license_info_2);
}

TEST_F(LicensingIntegrationTest, LicenseServerNotRunning) {
  auto claims = getLicenseServerTestLicenseClaims();
  // Use a different port to simulate a license server that is not running on that port.
  claims.license_server_port = 1234;

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(
        claims,
        "License error: License server error: connect() failed: Connection refused");
  });
}

TEST_F(LicensingIntegrationTest, LicenseServerLicenseWithoutHostname) {
  auto claims = getLicenseServerTestLicenseClaims();
  claims.license_server_hostname = "";

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(claims,
                                 "License error: Invalid license. License server "
                                 "validated license does not have a hostname.");
  });
}

TEST_F(LicensingIntegrationTest, LicenseServerLicenseWithoutPort) {
  auto claims = getLicenseServerTestLicenseClaims();
  claims.license_server_port = -1;

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(claims,
                                 "License error: Invalid license. License server "
                                 "validated license does not have a port.");
  });
}

TEST_F(LicensingIntegrationTest, LicenseServerLicenseWithInvalidLicenseServerHostId) {
  auto claims = getLicenseServerTestLicenseClaims();
  claims.license_server_host_id = getInvalidHostId();

  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    setLicenseAndAssertException(
        claims,
        "License error: License server error: License key has the wrong host ID.");
  });
}

TEST_F(LicensingIntegrationTest, InvalidLicenseVersion) {
  auto claims = getTestLicenseClaims();
  claims.license_version = 0;
  assertLicenseNotChangedByLambdaExecution([this, &claims] {
    std::stringstream error_message;
    error_message << "Your license version is incompatible with the "
                  << MAPD_VERSION_MAJOR << "." << MAPD_VERSION_MINOR << "."
                  << MAPD_VERSION_PATCH
                  << " release. Please contact HEAVY.AI support to request a version "
                     "compatible license.";
    setLicenseAndAssertException(claims, "License error: " + error_message.str());
  });
}

int main(int argc, char** argv) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  testing::InitGoogleTest(&argc, argv);

  namespace po = boost::program_options;
  po::options_description desc("Options");
  desc.add_options()("hostname",
                     po::value<std::string>(&g_hostname)->default_value(g_hostname),
                     "HeavyDB server hostname");
  desc.add_options()("port",
                     po::value<int32_t>(&g_tcp_port)->default_value(g_tcp_port),
                     "HeavyDB server TCP port");
  desc.add_options()("license-gen-private-key-file-path",
                     po::value<std::string>(&g_private_key_path)->required(),
                     "File path to the private key that will be used to generate "
                     "licenses for the test.");
  desc.add_options()("username",
                     po::value<std::string>(&g_username)->default_value(g_username),
                     "Username to use for logging into the HeavyDB instance");
  desc.add_options()("password",
                     po::value<std::string>(&g_password)->default_value(g_password),
                     "Password to use for logging into the HeavyDB instance");
  desc.add_options()("database",
                     po::value<std::string>(&g_database)->default_value(g_database),
                     "Database to connect to when logging into the HeavyDB instance");
  desc.add_options()(
      "license-server-hostname",
      po::value<std::string>(&g_hostname)->default_value(g_license_server_hostname),
      "License server hostname");
  desc.add_options()(
      "license-server-port",
      po::value<int32_t>(&g_tcp_port)->default_value(g_license_server_port),
      "License server port");

  po::variables_map vm;
  po::store(po::command_line_parser(argc, argv).options(desc).run(), vm);
  po::notify(vm);

  int err{0};
  try {
    err = RUN_ALL_TESTS();
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
  }

  return err;
}
