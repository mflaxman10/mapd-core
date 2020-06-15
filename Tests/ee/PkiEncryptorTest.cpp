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
 * @file PkiEncryptorTest.cpp
 * @brief Test suite for PkiEncryptor
 */

#include <gtest/gtest.h>
#include <boost/filesystem.hpp>

#include "Shared/ee/Encryption.h"
#include "Tests/TestHelpers.h"

class PkiEncryptorTest : public testing::Test {
 protected:
  inline static const std::string GENERATED_KEY_STORE_PATH{"./TestCert"};
  inline static const std::string EXISTING_KEY_STORE_PATH{
      "../../Tests/ee/Encryption/ValidCert/"};
  inline static const std::string EXPIRED_KEY_STORE_PATH{
      "../../Tests/ee/Encryption/ExpiredCert/"};
  inline static const std::string MISMATCHED_KEYS_KEY_STORE_PATH{
      "../../Tests/ee/Encryption/MismatchedKeys/"};
  inline static const std::string INVALID_CERT_KEY_STORE_PATH{
      "../../Tests/ee/Encryption/InvalidCert/"};
  inline static const std::string TEST_PLAIN_TEXT{"test plain text"};

  void TearDown() override {
    if (boost::filesystem::exists(GENERATED_KEY_STORE_PATH)) {
      boost::filesystem::remove_all(GENERATED_KEY_STORE_PATH);
    }
  }

  void assertNoPlainTextExists(const std::string& cipher_text) {
    ASSERT_TRUE(cipher_text.find("test") == std::string::npos);
    ASSERT_TRUE(cipher_text.find("plain") == std::string::npos);
    ASSERT_TRUE(cipher_text.find("text") == std::string::npos);
  }

  void assertException(std::function<void()> function, const std::string& error_message) {
    try {
      function();
      FAIL() << "An exception should have been thrown for this test case.";
    } catch (const std::exception& e) {
      ASSERT_EQ(error_message, e.what());
    }
  }
};

TEST_F(PkiEncryptorTest, GenerateEncryptionCertificate) {
  PkiEncryptor::setKeyStorePath(GENERATED_KEY_STORE_PATH);
  boost::filesystem::create_directory(GENERATED_KEY_STORE_PATH);
  PkiEncryptor::generateEncryptionCertificateIfNotExists();
  const auto cert_path = GENERATED_KEY_STORE_PATH + "/omnisci.pem";
  ASSERT_TRUE(boost::filesystem::exists(cert_path));

  const auto permissions = boost::filesystem::status(cert_path).permissions();
  ASSERT_EQ(permissions & boost::filesystem::perms::others_all,
            boost::filesystem::perms::no_perms);
  ASSERT_EQ(permissions & boost::filesystem::perms::group_all,
            boost::filesystem::perms::no_perms);
  ASSERT_EQ(permissions & boost::filesystem::perms::owner_exe,
            boost::filesystem::perms::no_perms);
  ASSERT_EQ(permissions & boost::filesystem::perms::owner_read,
            boost::filesystem::perms::owner_read);
  ASSERT_EQ(permissions & boost::filesystem::perms::owner_write,
            boost::filesystem::perms::owner_write);
}

TEST_F(PkiEncryptorTest, EncryptAndDecryptWithGeneratedCert) {
  PkiEncryptor::setKeyStorePath(GENERATED_KEY_STORE_PATH);
  boost::filesystem::create_directory(GENERATED_KEY_STORE_PATH);
  PkiEncryptor::generateEncryptionCertificateIfNotExists();

  const std::string cipher_text = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text);

  const std::string decrypted_text = PkiEncryptor::privateKeyDecrypt(cipher_text);
  ASSERT_EQ(TEST_PLAIN_TEXT, decrypted_text);
}

TEST_F(PkiEncryptorTest, EncryptAndDecryptWithExistingCert) {
  PkiEncryptor::setKeyStorePath(EXISTING_KEY_STORE_PATH);
  const std::string cipher_text = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text);

  const std::string decrypted_text = PkiEncryptor::privateKeyDecrypt(cipher_text);
  ASSERT_EQ(TEST_PLAIN_TEXT, decrypted_text);
}

TEST_F(PkiEncryptorTest, EncryptAndDecryptWithExpiredCert) {
  PkiEncryptor::setKeyStorePath(EXPIRED_KEY_STORE_PATH);
  const std::string cipher_text = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text);

  const std::string decrypted_text = PkiEncryptor::privateKeyDecrypt(cipher_text);
  ASSERT_EQ(TEST_PLAIN_TEXT, decrypted_text);
}

TEST_F(PkiEncryptorTest, EncryptAndDecryptWithMismatchedKeyPairs) {
  PkiEncryptor::setKeyStorePath(MISMATCHED_KEYS_KEY_STORE_PATH);
  const std::string cipher_text = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text);

  assertException([&]() { PkiEncryptor::privateKeyDecrypt(cipher_text); },
                  "An error occurred when attempting to decrypt cipher text.");
}

TEST_F(PkiEncryptorTest, EncryptWithInvalidCert) {
  PkiEncryptor::setKeyStorePath(INVALID_CERT_KEY_STORE_PATH);
  assertException([&]() { PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT); },
                  "An error occurred when attempting to encrypt plain text.");
}

TEST_F(PkiEncryptorTest, DecryptWithInvalidCert) {
  PkiEncryptor::setKeyStorePath(EXISTING_KEY_STORE_PATH);
  const std::string cipher_text = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text);

  PkiEncryptor::setKeyStorePath(INVALID_CERT_KEY_STORE_PATH);
  assertException([&]() { PkiEncryptor::privateKeyDecrypt(cipher_text); },
                  "An error occurred when attempting to decrypt cipher text.");
}

TEST_F(PkiEncryptorTest, EncryptSamePlainTextMultipleTimes) {
  PkiEncryptor::setKeyStorePath(EXISTING_KEY_STORE_PATH);
  const std::string cipher_text = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text);

  const std::string decrypted_text = PkiEncryptor::privateKeyDecrypt(cipher_text);
  ASSERT_EQ(TEST_PLAIN_TEXT, decrypted_text);

  const std::string cipher_text_2 = PkiEncryptor::publicKeyEncrypt(TEST_PLAIN_TEXT);
  assertNoPlainTextExists(cipher_text_2);

  const std::string decrypted_text_2 = PkiEncryptor::privateKeyDecrypt(cipher_text);
  ASSERT_EQ(TEST_PLAIN_TEXT, decrypted_text);

  ASSERT_NE(cipher_text, cipher_text_2);
}

int main(int argc, char** argv) {
  TestHelpers::init_logger_stderr_only(argc, argv);
  testing::InitGoogleTest(&argc, argv);

  int err{0};
  try {
    err = RUN_ALL_TESTS();
  } catch (const std::exception& e) {
    LOG(ERROR) << e.what();
  }

  return err;
}
