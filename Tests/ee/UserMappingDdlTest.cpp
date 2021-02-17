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

#ifndef BASE_PATH
#define BASE_PATH "./tmp"
#endif

extern bool g_enable_fsi;
extern bool g_enable_s3_fsi;

class UserMappingTest : public DBHandlerTestFixture {
 public:
  static void SetUpTestSuite() {
    createDBHandler();
    test_user_1_id = createTestUser("test_user_1", "test_pass");
    test_user_2_id = createTestUser("test_user_2", "test_pass");
    test_server_id = createTestS3Server("test_s3_server");
    test_server_id_2 = createTestLocalServer("test_local_server");
  }

  static void TearDownTestSuite() {
    loginAdmin();
    dropTestUser("test_user_1");
    dropTestUser("test_user_2");
    sql("DROP SERVER IF EXISTS test_s3_server;");
    sql("DROP SERVER IF EXISTS test_local_server;");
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
    DBHandlerTestFixture::TearDown();
  }

  static int32_t createTestUser(const std::string& user_name, const std::string& pass) {
    sql("CREATE USER " + user_name + " (password = '" + pass + "');");
    sql("GRANT ACCESS ON DATABASE omnisci TO " + user_name + ";");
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

  void assertExpectedUserMapping(const int32_t user_id,
                                 const int server_id = test_server_id) {
    auto& catalog = getCatalog();
    assertExpectedUserMappingAttributes(
        catalog.getUserMapping(user_id, server_id), user_id, server_id);
    auto user_mapping_from_storage =
        catalog.getUserMappingFromStorage(user_id, server_id);
    assertExpectedUserMappingAttributes(
        user_mapping_from_storage.get(), user_id, server_id);
  }

  void assertExpectedUserMappingAttributes(
      const foreign_storage::UserMapping* user_mapping,
      const int32_t user_id,
      const int server_id) {
    ASSERT_TRUE(user_mapping != nullptr);
    ASSERT_GT(user_mapping->id, 0);
    ASSERT_EQ(user_id, user_mapping->user_id);
    ASSERT_EQ(server_id, user_mapping->foreign_server_id);
    ASSERT_EQ(foreign_storage::UserMappingType::USER, user_mapping->type);
    assertEncryptedOptions(user_mapping->options);
  }

  void assertExpectedPublicUserMapping() {
    auto& catalog = getCatalog();
    auto user_mapping = catalog.getUserMapping(OMNISCI_ROOT_USER_ID, test_server_id);
    assertExpectedPublicUserMappingAttributes(user_mapping);
    auto user_mapping_from_storage =
        catalog.getUserMappingFromStorage(OMNISCI_ROOT_USER_ID, test_server_id);
    assertExpectedPublicUserMappingAttributes(user_mapping_from_storage.get());
  }

  void assertExpectedPublicUserMappingAttributes(
      const foreign_storage::UserMapping* user_mapping) {
    ASSERT_NE(nullptr, user_mapping);
    ASSERT_GT(user_mapping->id, 0);
    ASSERT_EQ(OMNISCI_ROOT_USER_ID, user_mapping->user_id);
    ASSERT_EQ(test_server_id, user_mapping->foreign_server_id);
    ASSERT_EQ(foreign_storage::UserMappingType::PUBLIC, user_mapping->type);
    assertEncryptedOptions(user_mapping->options);
  }

  void assertEncryptedOptions(const std::string& encrypted_options) {
    ASSERT_FALSE(encrypted_options.empty());
    ASSERT_TRUE(encrypted_options.find("S3_ACCESS_KEY") == std::string::npos);
    ASSERT_TRUE(encrypted_options.find("test_value_1") == std::string::npos);
    ASSERT_TRUE(encrypted_options.find("S3_SECRET_KEY") == std::string::npos);
    ASSERT_TRUE(encrypted_options.find("test_value_2") == std::string::npos);

    const auto& plain_text = PkiEncryptor::privateKeyDecrypt(encrypted_options);
    foreign_storage::OptionsContainer options_container{};
    options_container.populateOptionsMap(plain_text);

    const auto& options = options_container.options;
    ASSERT_FALSE(options.find("S3_ACCESS_KEY") == options.end());
    ASSERT_EQ("test_value_1", options.find("S3_ACCESS_KEY")->second);
    ASSERT_FALSE(options.find("S3_SECRET_KEY") == options.end());
    ASSERT_EQ("test_value_2", options.find("S3_SECRET_KEY")->second);
  }

  inline static int32_t test_user_1_id;
  inline static int32_t test_user_2_id;
  inline static int test_server_id;
  inline static int test_server_id_2;
};

class CreateUserMappingTest : public UserMappingTest {
 protected:
  static void SetUpTestSuite() { UserMappingTest::SetUpTestSuite(); }

  static void TearDownTestSuite() { UserMappingTest::TearDownTestSuite(); }
};

TEST_F(CreateUserMappingTest, WithCurrentUser) {
  login("test_user_1", "test_pass");
  sql("CREATE USER MAPPING FOR CURRENT_USER SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(getCurrentUser().userId);
}

TEST_F(CreateUserMappingTest, WithUsername) {
  sql("CREATE USER MAPPING FOR test_user_1 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(test_user_1_id);
}

TEST_F(CreateUserMappingTest, WithUsernameAndNonSuperUser) {
  login("test_user_1", "test_pass");
  queryAndAssertException(
      "CREATE USER MAPPING FOR test_user_2 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: User mappings for other users can only be created or dropped by admins "
      "or super users.");
}

TEST_F(CreateUserMappingTest, WithPublicUser) {
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedPublicUserMapping();
}

TEST_F(CreateUserMappingTest, WithPublicUserAndNonSuperUser) {
  login("test_user_1", "test_pass");
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Public user mappings can only be created or dropped by admins or super "
      "users.");
}

TEST_F(CreateUserMappingTest, ExistingUserMappingWithIfNotExists) {
  sql("CREATE USER MAPPING FOR CURRENT_USER SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  sql("CREATE USER MAPPING IF NOT EXISTS FOR CURRENT_USER SERVER test_s3_server WITH "
      "(S3_ACCESS_KEY = 'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(getCurrentUser().userId);
}

TEST_F(CreateUserMappingTest, ExistingUserMappingWithoutIfNotExists) {
  std::string query{
      "CREATE USER MAPPING FOR CURRENT_USER SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');"};
  sql(query);
  queryAndAssertException(
      query, "Exception: A user mapping already exists for user and foreign server.");
}

TEST_F(CreateUserMappingTest, WithPublicUserAndExistingUserSpecificMapping) {
  sql("CREATE USER MAPPING FOR test_user_1 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(test_user_1_id);
  assertExpectedPublicUserMapping();
}

TEST_F(CreateUserMappingTest, WithUsernameAndExistingPublicUserMapping) {
  sql("CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  sql("CREATE USER MAPPING FOR test_user_1 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(test_user_1_id);
  assertExpectedPublicUserMapping();
}

TEST_F(CreateUserMappingTest, NonExistentUsername) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR non_existent_user SERVER test_s3_server WITH "
      "(S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: User with name \"non_existent_user\" does not exist.");
}

TEST_F(CreateUserMappingTest, NonExistentServer) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR test_user_1 SERVER non_existent_server WITH "
      "(S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Foreign server with name \"non_existent_server\" does not exist.");
}

TEST_F(CreateUserMappingTest, FsiDisabled) {
  g_enable_fsi = false;
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: Syntax error at: FOR");
}

TEST_F(CreateUserMappingTest, UnsupportedOption) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (unsupported_option = "
      "'value');",
      "Exception: Invalid user mapping option \"UNSUPPORTED_OPTION\". Option must be one "
      "of the following: S3_ACCESS_KEY, S3_SECRET_KEY.");
}

TEST_F(CreateUserMappingTest, S3StorageMissingAccessKey) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_SECRET_KEY = "
      "'test_value_2');",
      "Exception: User mapping options must contain \"S3_ACCESS_KEY\".");
}

TEST_F(CreateUserMappingTest, S3StorageMissingSecretKey) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1');",
      "Exception: User mapping options must contain \"S3_SECRET_KEY\".");
}

TEST_F(CreateUserMappingTest, LocalFileStorage) {
  queryAndAssertException(
      "CREATE USER MAPPING FOR PUBLIC SERVER test_local_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');",
      "Exception: User mapping for the \"OMNISCI_CSV\" data wrapper can only be created "
      "for "
      "AWS S3 backed foreign servers.");
}

class DropUserMappingTest : public UserMappingTest {
 protected:
  static void SetUpTestSuite() { UserMappingTest::SetUpTestSuite(); }

  static void TearDownTestSuite() { UserMappingTest::TearDownTestSuite(); }

  void SetUp() override {
    UserMappingTest::SetUp();
    sql("CREATE USER MAPPING FOR CURRENT_USER SERVER test_s3_server WITH (S3_ACCESS_KEY "
        "= "
        "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
    sql("CREATE USER MAPPING FOR test_user_1 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
        "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
    sql("DROP SERVER IF EXISTS test_s3_server_1");
  }

  void assertNullUserMapping(const int32_t user_id,
                             const int server_id = test_server_id) {
    auto& catalog = getCatalog();
    ASSERT_EQ(nullptr, catalog.getUserMapping(user_id, server_id));
    ASSERT_EQ(nullptr, catalog.getUserMappingFromStorage(user_id, server_id));
  }

  void assertNullPublicUserMapping() {
    auto& catalog = getCatalog();
    ASSERT_EQ(nullptr, catalog.getUserMapping(OMNISCI_ROOT_USER_ID, test_server_id));
    ASSERT_EQ(nullptr,
              catalog.getUserMappingFromStorage(OMNISCI_ROOT_USER_ID, test_server_id));
  }
};

TEST_F(DropUserMappingTest, WithCurrentUser) {
  login("test_user_1", "test_pass");
  sql("DROP USER MAPPING FOR CURRENT_USER SERVER test_s3_server;");
  assertNullUserMapping(getCurrentUser().userId);
}

TEST_F(DropUserMappingTest, WithUsername) {
  sql("DROP USER MAPPING FOR test_user_1 SERVER test_s3_server;");
  assertNullUserMapping(test_user_1_id);
}

TEST_F(DropUserMappingTest, WithUsernameAndNonSuperUser) {
  login("test_user_1", "test_pass");
  queryAndAssertException("DROP USER MAPPING FOR test_user_1 SERVER test_s3_server;",
                          "Exception: User mappings for other users can only be created "
                          "or dropped by admins or super users.");
}

TEST_F(DropUserMappingTest, WithPublicUser) {
  sql("DROP USER MAPPING FOR PUBLIC SERVER test_s3_server;");
  assertNullPublicUserMapping();
}

TEST_F(DropUserMappingTest, WithPublicUserAndNonSuperUser) {
  login("test_user_1", "test_pass");
  queryAndAssertException("DROP USER MAPPING FOR PUBLIC SERVER test_s3_server;",
                          "Exception: Public user mappings can only be created or "
                          "dropped by admins or super users.");
}

TEST_F(DropUserMappingTest, NonExistentUserMappingWithIfExists) {
  createTestS3Server("test_s3_server_1");
  sql("DROP USER MAPPING IF EXISTS FOR CURRENT_USER SERVER test_s3_server_1;");
  sql("DROP SERVER test_s3_server_1;");
}

TEST_F(DropUserMappingTest, NonExistentUserMappingWithoutIfExists) {
  createTestS3Server("test_s3_server_1");
  queryAndAssertException(
      "DROP USER MAPPING FOR CURRENT_USER SERVER test_s3_server_1;",
      "Exception: A user mapping does not exist for user and foreign server.");
  sql("DROP SERVER test_s3_server_1;");
}

TEST_F(DropUserMappingTest, NonExistentUsername) {
  queryAndAssertException(
      "DROP USER MAPPING FOR non_existent_user SERVER test_s3_server;",
      "Exception: User with name \"non_existent_user\" does not exist.");
}

TEST_F(DropUserMappingTest, NonExistentServer) {
  queryAndAssertException(
      "DROP USER MAPPING FOR test_user_1 SERVER non_existent_server;",
      "Exception: Foreign server with name \"non_existent_server\" does not exist.");
}

TEST_F(DropUserMappingTest, DropServer) {
  auto server_id = createTestS3Server("test_s3_server_1");
  sql("CREATE USER MAPPING FOR CURRENT_USER SERVER test_s3_server_1 WITH (S3_ACCESS_KEY "
      "= "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(getCurrentUser().userId, server_id);
  sql("DROP SERVER test_s3_server_1;");
  assertNullUserMapping(getCurrentUser().userId, server_id);
}

TEST_F(DropUserMappingTest, DropUser) {
  auto user_id = createTestUser("test_user_3", "test_pass");
  sql("CREATE USER MAPPING FOR test_user_3 SERVER test_s3_server WITH (S3_ACCESS_KEY = "
      "'test_value_1', S3_SECRET_KEY = 'test_value_2');");
  assertExpectedUserMapping(user_id);
  sql("DROP USER test_user_3;");
  assertNullUserMapping(user_id);
}

TEST_F(DropUserMappingTest, FsiDisabled) {
  g_enable_fsi = false;
  queryAndAssertException("DROP USER MAPPING FOR test_user_1 SERVER test_s3_server;",
                          "Exception: Syntax error at: FOR");
}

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
