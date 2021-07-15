/*
 * Copyright 2020 OmniSci, Inc.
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

/**
 * @file UserMappingDdlTest.cpp
 * @brief Test suite for user mapping DDL commands
 */

#include <gtest/gtest.h>

#include "Catalog/OptionsContainer.h"
#include "DataMgr/ForeignStorage/ForeignDataWrapperFactory.h"
#include "Shared/StringTransform.h"
#include "Shared/ee/Encryption.h"
#include "Tests/DBHandlerTestHelpers.h"
#include "Tests/TestHelpers.h"
#ifdef EE_FSI_ODBC
#include "DataMgr/ForeignStorage/ee/ODBC/OdbcDataWrapper.h"
#endif  // EE_FSI_ODBC

#ifndef BASE_PATH
#define BASE_PATH "./tmp"
#endif

#ifdef HAVE_AWS_S3
extern bool g_enable_fsi;
extern bool g_enable_s3_fsi;
#endif

class UserMappingTest : public DBHandlerTestFixture {
 protected:
  void assertExpectedPublicUserMapping(
      const int server_id,
      const std::map<std::string, std::string>& expected_mapping) {
    auto& catalog = getCatalog();
    auto user_mapping = catalog.getUserMapping(OMNISCI_ROOT_USER_ID, server_id);
    assertExpectedPublicUserMappingAttributes(user_mapping, server_id, expected_mapping);
    auto user_mapping_from_storage =
        catalog.getUserMappingFromStorage(OMNISCI_ROOT_USER_ID, server_id);
    assertExpectedPublicUserMappingAttributes(
        user_mapping_from_storage.get(), server_id, expected_mapping);
  }

  void assertExpectedPublicUserMappingAttributes(
      const foreign_storage::UserMapping* user_mapping,
      const int server_id,
      const std::map<std::string, std::string>& expected_mapping) {
    ASSERT_NE(nullptr, user_mapping);
    ASSERT_GT(user_mapping->id, 0);
    ASSERT_EQ(OMNISCI_ROOT_USER_ID, user_mapping->user_id);
    ASSERT_EQ(server_id, user_mapping->foreign_server_id);
    ASSERT_EQ(foreign_storage::UserMappingType::PUBLIC, user_mapping->type);
    assertEncryptedOptions(user_mapping->options, expected_mapping);
  }

  void assertEncryptedOptions(const std::string& encrypted_options,
                              std::map<std::string, std::string> expected_mapping) {
    ASSERT_FALSE(encrypted_options.empty());
    for (auto const& [attr, val] : expected_mapping) {
      ASSERT_TRUE(encrypted_options.find(attr) == std::string::npos);
      ASSERT_TRUE(encrypted_options.find(val) == std::string::npos);
    }

    const auto& plain_text = PkiEncryptor::privateKeyDecrypt(encrypted_options);
    foreign_storage::OptionsContainer options_container{};
    options_container.populateOptionsMap(plain_text);

    const auto& options = options_container.options;
    for (auto const& [attr, val] : expected_mapping) {
      ASSERT_FALSE(options.find(attr) == options.end());
      ASSERT_EQ(val, options.find(attr)->second);
    }
  }
};

#ifdef HAVE_AWS_S3
class S3UserMappingTest : public UserMappingTest {
 public:
  inline static const std::map<std::string, std::string> S3_EXPECTED_MAP_ = {
      {"S3_ACCESS_KEY", "test_value_1"},
      {"S3_SECRET_KEY", "test_value_2"}};

  static void SetUpTestSuite() {
    createDBHandler();
    test_user_1_id = createTestUser("test_user_1", "test_pass");
    test_user_2_id = createTestUser("test_user_2", "test_pass");
    test_server_id = createTestS3Server("test_s3_server");
    test_server_id_2 = createTestLocalServer("test_local_server");
    login("test_user_1", "test_pass");
    test_server_id_user = createTestS3Server("test_s3_user_server");
    loginAdmin();
  }

  static void TearDownTestSuite() {
    loginAdmin();
    dropTestUser("test_user_1");
    dropTestUser("test_user_2");
    sql("DROP SERVER IF EXISTS test_s3_server;");
    sql("DROP SERVER IF EXISTS test_local_server;");
    sql("DROP SERVER IF EXISTS test_s3_user_server;");
  }

 protected:
  void SetUp() override {
    g_enable_fsi = true;
    DBHandlerTestFixture::SetUp();
  }

  void TearDown() override {
    g_enable_fsi = true;
    getCatalog().dropUserMapping(test_user_1_id, test_server_id, true);
    getCatalog().dropUserMapping(test_user_2_id, test_server_id, true);
    getCatalog().dropUserMapping(OMNISCI_ROOT_USER_ID, test_server_id, true);
    getCatalog().dropUserMapping(OMNISCI_ROOT_USER_ID, test_server_id_2, true);
    getCatalog().dropUserMapping(OMNISCI_ROOT_USER_ID, test_server_id_user, true);
    DBHandlerTestFixture::TearDown();
  }

  static int32_t createTestUser(const std::string& user_name, const std::string& pass) {
    sql("CREATE USER " + user_name + " (password = '" + pass + "');");
    sql("GRANT ACCESS ON DATABASE omnisci TO " + user_name + ";");
    sql("GRANT CREATE SERVER ON DATABASE omnisci TO " + user_name + ";");
    Catalog_Namespace::UserMetadata user_metadata{};
    Catalog_Namespace::SysCatalog::instance().getMetadataForUser(user_name,
                                                                 user_metadata);
    return user_metadata.userId;
  }

  static void dropTestUser(const std::string& user_name) {
    try {
      sql("DROP USER " + user_name + ";");
    } catch (const std::exception& e) {
      // Swallow and log exceptions that may occur, since there is no "IF EXISTS" option.
      LOG(WARNING) << e.what();
    }
  }

  static int createTestS3Server(const std::string& server_name) {
    sql("CREATE SERVER " + server_name +
        " FOREIGN DATA WRAPPER omnisci_csv "
        "WITH (storage_type = 'AWS_S3', s3_bucket = 'test_bucket', aws_region = "
        "'test_region');");
    return getCatalog().getForeignServer(server_name)->id;
  }

  static int createTestLocalServer(const std::string& server_name) {
    sql("CREATE SERVER " + server_name +
        " FOREIGN DATA WRAPPER omnisci_csv "
        "WITH (storage_type = 'LOCAL_FILE', base_path = '/test_path/');");
    return getCatalog().getForeignServer(server_name)->id;
  }

  inline static int32_t test_user_1_id;
  inline static int32_t test_user_2_id;
  inline static int test_server_id;
  inline static int test_server_id_2;
  inline static int test_server_id_user;
};

class CreateS3UserMappingTest : public S3UserMappingTest {
 protected:
  static void SetUpTestSuite() { S3UserMappingTest::SetUpTestSuite(); }

  static void TearDownTestSuite() { S3UserMappingTest::TearDownTestSuite(); }
};

TEST_F(CreateS3UserMappingTest, NotPublic) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR test_user_2 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Invalid user 'test_user_2' specified for CREATE or DROP USER MAPPING "
      "command. Only PUBLIC user mappings are supported.");
}

TEST_F(CreateS3UserMappingTest, WithPublicUser) {
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedPublicUserMapping(test_server_id, S3_EXPECTED_MAP_);
}

TEST_F(CreateS3UserMappingTest, WithPublicUserAndNonSuperUser) {
  login("test_user_1", "test_pass");
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Public user mappings can only be created or dropped by super user or "
      "owner of the "
      "server.");
}

TEST_F(CreateS3UserMappingTest, WithPublicUserAndNonSuperUserOwner) {
  login("test_user_1", "test_pass");
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_user_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedPublicUserMapping(test_server_id_user, S3_EXPECTED_MAP_);
}

TEST_F(CreateS3UserMappingTest, ExistingUserMappingWithIfNotExists) {
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  sql("CREATE USER MAPPING IF NOT EXISTS FOR PUBLIC SERVER test_s3_server WITH "
      "(S3_ACCESS_KEY = 'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedPublicUserMapping(test_server_id, S3_EXPECTED_MAP_);
}

TEST_F(CreateS3UserMappingTest, ExistingUserMappingWithoutIfNotExists) {
  std::string query{
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');"};
  sql(query);
  queryAndAssertException(
      query, "Exception: A user mapping already exists for user and foreign server.");
}

TEST_F(CreateS3UserMappingTest, NonExistentServer) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER non_existent_server WITH "
      "(S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Foreign server with name \"non_existent_server\" does not exist.");
}

TEST_F(CreateS3UserMappingTest, FsiDisabled) {
  g_enable_fsi = false;
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Unsupported DDL command");
}

TEST_F(CreateS3UserMappingTest, UnsupportedOption) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (unsupported_option = "
      "'value');",
      "Exception: Invalid user mapping option \"UNSUPPORTED_OPTION\". Option must be one "
      "of the following: S3_ACCESS_KEY, S3_SECRET_KEY, S3_SESSION_TOKEN.");
}

TEST_F(CreateS3UserMappingTest, S3StorageMissingAccessKey) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_SECRET_KEY = "
      "'test_value_2');",
      "Exception: User mapping options must contain \"S3_ACCESS_KEY\".");
}

TEST_F(CreateS3UserMappingTest, S3StorageMissingSecretKey) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1');",
      "Exception: User mapping options must contain \"S3_SECRET_KEY\".");
}

TEST_F(CreateS3UserMappingTest, LocalFileStorage) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_local_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: User mapping for the \"OMNISCI_CSV\" data wrapper can only be created "
      "for "
      "AWS S3 backed foreign servers.");
}

class DropS3UserMappingTest : public S3UserMappingTest {
 protected:
  static void SetUpTestSuite() { S3UserMappingTest::SetUpTestSuite(); }

  static void TearDownTestSuite() { S3UserMappingTest::TearDownTestSuite(); }

  void SetUp() override {
    S3UserMappingTest::SetUp();
    sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_user_server WITH (S3_ACCESS_KEY "
        "= "
        "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
    sql("DROP SERVER IF EXISTS test_s3_server_1");
  }

  void assertNullPublicUserMapping(const int server_id) {
    auto& catalog = getCatalog();
    ASSERT_EQ(nullptr, catalog.getUserMapping(OMNISCI_ROOT_USER_ID, server_id));
    ASSERT_EQ(nullptr,
              catalog.getUserMappingFromStorage(OMNISCI_ROOT_USER_ID, server_id));
  }
};

TEST_F(DropS3UserMappingTest, NotPublic) {
  queryAndAssertException(
      "DROP USER MAPPING FOR test_user_1 SERVER test_s3_server;",
      "Exception: Invalid user 'test_user_1' specified for CREATE or DROP USER MAPPING "
      "command. Only PUBLIC user mappings are supported.");
}

TEST_F(DropS3UserMappingTest, WithPublicUser) {
  sql("DROP USER MAPPING FOR PUBLIC SERVER test_s3_user_server;");
  assertNullPublicUserMapping(test_server_id_user);
}

TEST_F(DropS3UserMappingTest, WithPublicUserAndNonSuperUser) {
  login("test_user_1", "test_pass");
  queryAndAssertException(
      "DROP USER MAPPING FOR PUBLIC SERVER test_s3_server;",
      "Exception: Public user mappings can only be created or dropped by super user or "
      "owner of the "
      "server.");
}

TEST_F(DropS3UserMappingTest, WithPublicUserAndNonSuperUserOwner) {
  login("test_user_1", "test_pass");
  sql("DROP USER MAPPING FOR PUBLIC SERVER test_s3_user_server;");
  assertNullPublicUserMapping(test_server_id_user);
}

TEST_F(DropS3UserMappingTest, NonExistentUserMappingWithIfExists) {
  createTestS3Server("test_s3_server_1");
  sql("DROP USER MAPPING IF EXISTS FOR PUBLIC SERVER test_s3_server_1;");
  sql("DROP SERVER test_s3_server_1;");
}

TEST_F(DropS3UserMappingTest, NonExistentUserMappingWithoutIfExists) {
  createTestS3Server("test_s3_server_1");
  queryAndAssertException(
      "DROP USER MAPPING FOR PUBLIC SERVER test_s3_server_1;",
      "Exception: A user mapping does not exist for user and foreign server.");
  sql("DROP SERVER test_s3_server_1;");
}

TEST_F(DropS3UserMappingTest, NonExistentServer) {
  queryAndAssertException(
      "DROP USER MAPPING FOR PUBLIC SERVER non_existent_server;",
      "Exception: Foreign server with name \"non_existent_server\" does not exist.");
}

TEST_F(DropS3UserMappingTest, DropServer) {
  auto server_id = createTestS3Server("test_s3_server_1");
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server_1 WITH (S3_ACCESS_KEY "
      "= "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedPublicUserMapping(server_id, S3_EXPECTED_MAP_);
  sql("DROP SERVER test_s3_server_1;");
  assertNullPublicUserMapping(server_id);
}

TEST_F(DropS3UserMappingTest, FsiDisabled) {
  g_enable_fsi = false;
  queryAndAssertException("DROP USER MAPPING FOR PUBLIC SERVER test_s3_server;",
                          "Exception: Unsupported DDL command");
}
#endif

class UserMappingOptionObfuscationTest : public testing::TestWithParam<std::string> {
 public:
  static std::set<std::string> getAllUserMappingOptions() {
    std::set<std::string> user_mapping_options;
    for (const auto& data_wrapper :
         foreign_storage::DataWrapperType::supported_data_wrapper_types) {
      auto& data_wrapper_options =
          foreign_storage::ForeignDataWrapperFactory::createForValidation(
              std::string{data_wrapper})
              .getSupportedUserMappingOptions();
      for (const auto& option : data_wrapper_options) {
        user_mapping_options.emplace(option);
      }
    }
    return user_mapping_options;
  }
};

TEST_P(UserMappingOptionObfuscationTest, OptionIsObfuscated) {
  std::string expected_obfuscated_text{"{" + GetParam() + " = 'XXXXXXXX'}"};
  auto actual_obfuscated_text =
      hide_sensitive_data_from_query("{" + GetParam() + " = 'test_value'}");
  ASSERT_EQ(expected_obfuscated_text, actual_obfuscated_text);
}

INSTANTIATE_TEST_SUITE_P(
    OptionObfuscationTest,
    UserMappingOptionObfuscationTest,
    testing::ValuesIn(UserMappingOptionObfuscationTest::getAllUserMappingOptions()),
    [](const auto& param_info) { return param_info.param; });

#ifdef EE_FSI_ODBC
class OdbcUserMappingTests : public UserMappingTest,
                             public ::testing::WithParamInterface<std::string> {
 public:
  inline static const std::map<std::string, std::string> ODBC_DSN_EXPECTED_MAP_ = {
      {"USERNAME", "odbc_user"},
      {"PASSWORD", "odbc_password"}};
  inline static const std::map<std::string, std::string> ODBC_CNSTR_EXPECTED_MAP_ = {
      {"CREDENTIAL_STRING", "odbc_credential_string"}};

  inline static const std::string DATA_SOURCE_NAME_ = "data_source_name";
  inline static const std::string CONNECTION_STRING_ = "connection_string";

  static void SetUpTestSuite() { createDBHandler(); }

  void TearDown() { sql("DROP SERVER IF EXISTS odbc_mapping_test_server"); }

 protected:
  static int createOdbcServer(const std::string& data_source_name = "",
                              const std::string& connection_string = "") {
    CHECK(data_source_name.size() || connection_string.size())
        << "\"data_source_name\" or \"connection_string\" is required for creating an "
           "ODBC server";
    CHECK(!(data_source_name.size() && connection_string.size()))
        << "\"data_source_name\" and \"connection_string\" cannot both be specified when "
           "creating an ODBC server";
    auto queryString =
        "CREATE SERVER odbc_mapping_test_server FOREIGN DATA WRAPPER omnisci_odbc WITH ("s;
    if (data_source_name.size()) {
      queryString += "DATA_SOURCE_NAME='" + data_source_name + "');";
    } else if (connection_string.size()) {
      queryString += "CONNECTION_STRING='" + connection_string + "');";
    }
    sql(queryString);
    return getCatalog().getForeignServer("odbc_mapping_test_server")->id;
  }

  static int createOdbcDsnServer(const std::string& data_source_name) {
    return createOdbcServer(data_source_name);
  }

  static int createOdbcCnstrServer(const std::string& connection_string) {
    return createOdbcServer("", connection_string);
  }
};

TEST_P(OdbcUserMappingTests, DataSourceNameValidOptions) {
  const auto server_id = createOdbcDsnServer(GetParam());
  std::string queryStmt =
      "CREATE USER MAPPING FOR PUBLIC SERVER odbc_mapping_test_server WITH "
      "(username='odbc_user', password='odbc_password');";
  sql(queryStmt);
  assertExpectedPublicUserMapping(server_id, ODBC_DSN_EXPECTED_MAP_);
}
TEST_P(OdbcUserMappingTests, DataSourceNameInvalidOptions) {
  createOdbcDsnServer(GetParam());
  std::string queryStmt =
      "CREATE USER MAPPING FOR PUBLIC SERVER odbc_mapping_test_server WITH "
      "(credential_string='odbc_credential_str');";
  queryAndAssertException(queryStmt,
                          "Exception: \"CREDENTIAL_STRING\" is not a supported user "
                          "option for the server option \"DATA_SOURCE_NAME\"");
}
TEST_P(OdbcUserMappingTests, ConnectionStringValidOptions) {
  const auto server_id = createOdbcCnstrServer(GetParam());
  std::string queryStmt =
      "CREATE USER MAPPING FOR PUBLIC SERVER odbc_mapping_test_server WITH "
      "(credential_string='odbc_credential_string');";
  sql(queryStmt);
  assertExpectedPublicUserMapping(server_id, ODBC_CNSTR_EXPECTED_MAP_);
}
TEST_P(OdbcUserMappingTests, ConnectionStringInvalidOptions) {
  createOdbcCnstrServer(GetParam());
  std::string queryStmt =
      "CREATE USER MAPPING FOR PUBLIC SERVER odbc_mapping_test_server WITH "
      "(username='odbc_user', password='odbc_password');";
  queryAndAssertException(queryStmt,
                          "Exception: \"USERNAME\" is not a supported user "
                          "option for the server option \"CONNECTION_STRING\"");
}

INSTANTIATE_TEST_SUITE_P(OdbcUserMappingTests,
                         OdbcUserMappingTests,
                         testing::Values("sqlite", "postgres"));
#endif  // EE_FSI_ODBC

int main(int argc, char** argv) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  testing::InitGoogleTest(&argc, argv);
  PkiEncryptor::setKeyStorePath("../../Tests/ee/Encryption/ValidCert/");
  g_enable_fsi = true;
  g_enable_s3_fsi = true;

  int err{0};
  try {
    err = RUN_ALL_TESTS();
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
  }

  return err;
}
