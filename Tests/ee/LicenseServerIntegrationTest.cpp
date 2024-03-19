/*
 * Copyright 2024 HEAVY.AI, Inc.
 */

/**
 * @file LicenseServerIntegrationTest.cpp
 * @brief Integration test suite for the License Server
 *
 */

#include <string>

#include <gtest/gtest.h>
#include <thrift/protocol/TBinaryProtocol.h>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>

#include "Licensing/Licensing.h"
#include "Shared/StringTransform.h"
#include "Shared/ThriftClient.h"
#include "Tests/TestHelpers.h"
#include "Tests/ee/TestLicenseUtil.h"
#include "gen-cpp/LicenseServer.h"

std::string g_hostname{"localhost"};
int32_t g_tcp_port{6280};
std::string g_private_key_path;

constexpr int64_t kDayInSeconds{24 * 60 * 60};

// Steps for running the integration tests:
// 1. Build the `license_server` and `LicenseServerIntegrationTest` targets using the
// `-DENABLE_LICENSING=on` and
// `-DENABLE_LICENSE_TESTING=on` flags.
// 2. Navigate to the build directory.
// 3. Run the start_and_run_license_server_test.sh script.
class LicenseServerIntegrationTest : public testing::Test {
 public:
  LicenseServerIntegrationTest()
      : license_server_client_{getThriftProtocol()}, license_util_(g_private_key_path) {}

  std::shared_ptr<TBinaryProtocol> getThriftProtocol() {
    auto client_connection = std::make_shared<ThriftClientConnection>();
    auto transport =
        client_connection->open_buffered_client_transport(g_hostname, g_tcp_port, {});
    transport->open();
    return std::make_shared<TBinaryProtocol>(transport);
  }

  std::string generateUUID() {
    auto uuid = boost::uuids::random_generator()();
    return boost::uuids::to_string(uuid);
  }

  std::string generateLicenseKey() {
    return license_util_.generateLicense(getTestLicenseClaims());
  }

  Licensing::Claims getTestLicenseClaims() {
    Licensing::Claims claims;
    claims.edition = "enterprise";
    claims.issuer = "HEAVYAI";
    claims.license_version = 2;
    claims.validation_type = "LICENSE_SERVER";
    claims.license_server_host_id = Licensing::get_host_id();
    CHECK(!claims.license_server_host_id.empty());

    const auto time_since_epoch = std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count();
    claims.not_before = time_since_epoch - kDayInSeconds;
    claims.remind_start = time_since_epoch + kDayInSeconds;
    claims.soft_exp = time_since_epoch + kDayInSeconds;
    claims.expires_at = time_since_epoch + kDayInSeconds;
    claims.nonce = generateUUID();  // Ensure unique license keys are generated.
    return claims;
  }

  void validateLicenseAndAssertException(const TValidationRequest& request,
                                         const std::string& error_message) {
    executeLambdaAndAssertLicenseServerException(
        [this, &request] { license_server_client_.validate_license(request); },
        error_message);
  }

  void deregisterDeploymentAndAssertException(const std::string& deployment_id,
                                              const std::string& license_key,
                                              const std::string& error_message) {
    executeLambdaAndAssertLicenseServerException(
        [this, &deployment_id, &license_key] {
          TDeregisterRequest deregister_request;
          deregister_request.deployment_id = deployment_id;
          deregister_request.license_key = license_key;
          license_server_client_.deregister_deployment(deregister_request);
        },
        error_message);
  }

  template <typename Lambda>
  void executeLambdaAndAssertLicenseServerException(Lambda lambda,
                                                    const std::string& error_message) {
    try {
      lambda();
      FAIL() << "An exception should have been thrown for this test case.";
    } catch (const TLicenseServerException& e) {
      EXPECT_EQ(e.error_msg, error_message);
    }
  }

  LicenseServerClient license_server_client_;
  TestLicenseUtil license_util_;
};

TEST_F(LicenseServerIntegrationTest, ValidateSingleDeployment) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));
}

TEST_F(LicenseServerIntegrationTest, ValidateSingleDeploymentWithOldDeploymentId) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  request.old_deployment_id = request.deployment_id;
  request.deployment_id = generateUUID();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  request.deployment_id = request.old_deployment_id;
  request.old_deployment_id = "";

  // An attempt to use the old deployment ID again should fail.
  validateLicenseAndAssertException(request,
                                    "The maximum number of allowed deployments has been "
                                    "exceeded for this license key.");
}

TEST_F(LicenseServerIntegrationTest,
       ValidateSingleDeploymentWithNonExistentOldDeploymentId) {
  TValidationRequest request;
  request.old_deployment_id = generateUUID();
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));
}

TEST_F(LicenseServerIntegrationTest, ValidateMaxNumberOfNodesExceeded) {
  auto claims = getTestLicenseClaims();
  claims.num_nodes = 2;
  claims.num_gpus = -1;

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);

  for (int32_t i = 0; i < claims.num_nodes; i++) {
    request.deployment_id = generateUUID();
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }

  request.deployment_id = generateUUID();
  validateLicenseAndAssertException(request,
                                    "The maximum number of allowed deployments has been "
                                    "exceeded for this license key.");
}

TEST_F(LicenseServerIntegrationTest, ValidateMaxNumberOfNodesForSameDeployment) {
  auto claims = getTestLicenseClaims();
  claims.num_nodes = 2;
  claims.num_gpus = -1;

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);
  request.deployment_id = generateUUID();

  for (int32_t i = 0; i < claims.num_nodes + 1; i++) {
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }
}

TEST_F(LicenseServerIntegrationTest, ValidateMaxNumberOfGpusExceeded) {
  auto claims = getTestLicenseClaims();
  claims.num_gpus = 2;
  claims.num_nodes = -1;

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);
  request.num_gpus_in_use = 1;

  for (int32_t i = 0; i < claims.num_gpus; i++) {
    request.deployment_id = generateUUID();
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }

  request.deployment_id = generateUUID();
  validateLicenseAndAssertException(
      request,
      "The maximum number of allowed GPUs across all deployments has been exceeded for "
      "this license key.");
}

TEST_F(LicenseServerIntegrationTest, ValidateMaxNumberOfGpusForSameDeployment) {
  auto claims = getTestLicenseClaims();
  claims.num_gpus = 2;
  claims.num_nodes = -1;

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);
  request.num_gpus_in_use = 1;
  request.deployment_id = generateUUID();

  for (int32_t i = 0; i < claims.num_gpus + 1; i++) {
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }
}

TEST_F(LicenseServerIntegrationTest, ValidateNumberOfNodesCappedByMaxNumberOfGpus) {
  auto claims = getTestLicenseClaims();
  claims.num_nodes = 5;
  claims.num_gpus = 2;
  ASSERT_LT(claims.num_gpus, claims.num_nodes);

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);
  request.num_gpus_in_use = 1;

  for (int32_t i = 0; i < claims.num_gpus; i++) {
    request.deployment_id = generateUUID();
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }

  request.deployment_id = generateUUID();
  validateLicenseAndAssertException(
      request,
      "The maximum number of allowed GPUs across all deployments has been exceeded for "
      "this license key.");
}

TEST_F(LicenseServerIntegrationTest, ValidateNumberOfGpusCappedByMaxNumberOfNodes) {
  auto claims = getTestLicenseClaims();
  claims.num_nodes = 2;
  claims.num_gpus = 5;
  ASSERT_LT(claims.num_nodes, claims.num_gpus);

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);
  request.num_gpus_in_use = 1;

  for (int32_t i = 0; i < claims.num_nodes; i++) {
    request.deployment_id = generateUUID();
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }

  request.deployment_id = generateUUID();
  validateLicenseAndAssertException(request,
                                    "The maximum number of allowed deployments has been "
                                    "exceeded for this license key.");
}

TEST_F(LicenseServerIntegrationTest, ValidateUnlimitedNumberOfNodesAndGpus) {
  auto claims = getTestLicenseClaims();
  claims.num_nodes = -1;
  claims.num_gpus = -1;

  TValidationRequest request;
  request.license_key = license_util_.generateLicense(claims);
  request.num_gpus_in_use = 1;

  // The value of deployment_count is arbitrary.
  constexpr size_t deployment_count{10};
  for (size_t i = 0; i < deployment_count; i++) {
    request.deployment_id = generateUUID();
    EXPECT_NO_THROW(license_server_client_.validate_license(request));
  }
}

TEST_F(LicenseServerIntegrationTest, ValidateMultipleDeploymentsWithDifferentLicenses) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();
  EXPECT_NO_THROW(license_server_client_.validate_license(request));
}

TEST_F(LicenseServerIntegrationTest, ValidateWrongLicenseServerNodeLockedLicense) {
  TValidationRequest request;
  request.deployment_id = generateUUID();

  auto claims = getTestLicenseClaims();
  // Make the license server host ID invalid by reversing it.
  std::reverse(claims.license_server_host_id.begin(),
               claims.license_server_host_id.end());
  request.license_key = license_util_.generateLicense(claims);
  validateLicenseAndAssertException(request, "License key has the wrong host ID.");
}

TEST_F(LicenseServerIntegrationTest,
       ValidateMultipleDeploymentsWithAWrongLicenseServerNodeLockedLicense) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  auto claims = getTestLicenseClaims();
  // Make the license server host ID invalid by reversing it.
  std::reverse(claims.license_server_host_id.begin(),
               claims.license_server_host_id.end());
  request.license_key = license_util_.generateLicense(claims);
  request.deployment_id = generateUUID();
  validateLicenseAndAssertException(request, "License key has the wrong host ID.");
}

TEST_F(LicenseServerIntegrationTest, ValidateNoValidationTypeInLicenseClaim) {
  TValidationRequest request;
  request.deployment_id = generateUUID();

  auto claims = getTestLicenseClaims();
  claims.validation_type = "";
  request.license_key = license_util_.generateLicense(claims);
  validateLicenseAndAssertException(
      request, "License key cannot be used for license server validation.");
}

TEST_F(LicenseServerIntegrationTest, ValidateNodeLockedValidationTypeInLicenseClaim) {
  TValidationRequest request;
  request.deployment_id = generateUUID();

  auto claims = getTestLicenseClaims();
  claims.validation_type = "NODE_LOCKED";
  claims.host_id = Licensing::get_host_id();
  request.license_key = license_util_.generateLicense(claims);
  validateLicenseAndAssertException(
      request, "License key cannot be used for license server validation.");
}

TEST_F(LicenseServerIntegrationTest, ValidateMalformedLicenseKey) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  auto license_token_components = split(request.license_key, ".");
  ASSERT_EQ(license_token_components.size(), size_t(3));

  // Create an invalid token by swapping the encoded token header and signature.
  std::swap(license_token_components[0], license_token_components[2]);
  request.license_key = join(license_token_components, ".");

  validateLicenseAndAssertException(
      request, "License key could not be processed: Failed to parse key");
}

TEST_F(LicenseServerIntegrationTest, ValidateMissingDeploymentId) {
  TValidationRequest request;
  request.license_key = generateLicenseKey();
  validateLicenseAndAssertException(request, "Deployment ID cannot be empty.");
}

TEST_F(LicenseServerIntegrationTest, ValidateMissingLicenseKey) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  validateLicenseAndAssertException(request, "License key cannot be empty.");
}

TEST_F(LicenseServerIntegrationTest, ValidateInvalidNumGpusInUse) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();
  request.num_gpus_in_use = -1;

  validateLicenseAndAssertException(request,
                                    "Invalid num_gpus_in_use value (-1) set in request.");
}

TEST_F(LicenseServerIntegrationTest, DeregisterExistingDeploymentId) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  TDeregisterRequest deregister_request;
  deregister_request.deployment_id = request.deployment_id;
  deregister_request.license_key = request.license_key;
  EXPECT_NO_THROW(license_server_client_.deregister_deployment(deregister_request));
}

TEST_F(LicenseServerIntegrationTest, DeregisterAndReValidateExistingDeploymentId) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  TDeregisterRequest deregister_request;
  deregister_request.deployment_id = request.deployment_id;
  deregister_request.license_key = request.license_key;
  EXPECT_NO_THROW(license_server_client_.deregister_deployment(deregister_request));

  EXPECT_NO_THROW(license_server_client_.validate_license(request));
}

TEST_F(LicenseServerIntegrationTest, DeregisterNonExistentDeploymentId) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  const auto non_existent_deployment_id = generateUUID();
  deregisterDeploymentAndAssertException(
      non_existent_deployment_id,
      request.license_key,
      "No entry found for deployment ID: " + non_existent_deployment_id);
}

TEST_F(LicenseServerIntegrationTest, DeregisterNonExistentLicenseKey) {
  TValidationRequest request;
  request.deployment_id = generateUUID();
  request.license_key = generateLicenseKey();

  EXPECT_NO_THROW(license_server_client_.validate_license(request));

  const auto non_existent_license_key = generateLicenseKey();
  deregisterDeploymentAndAssertException(
      request.deployment_id,
      non_existent_license_key,
      "No entry found for deployment ID: " + request.deployment_id);
}

int main(int argc, char** argv) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  testing::InitGoogleTest(&argc, argv);

  namespace po = boost::program_options;
  po::options_description desc("Options");
  desc.add_options()("hostname",
                     po::value<std::string>(&g_hostname)->default_value(g_hostname),
                     "License server hostname");
  desc.add_options()("port",
                     po::value<int32_t>(&g_tcp_port)->default_value(g_tcp_port),
                     "License server TCP port");
  desc.add_options()("license-gen-private-key-file-path",
                     po::value<std::string>(&g_private_key_path)->required(),
                     "File path to the private key that will be used to generate "
                     "licenses for the test.");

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
