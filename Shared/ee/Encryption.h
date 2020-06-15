#pragma once

#include <string>

class PkiEncryptor {
 public:
  /**
   * Generates a new encryption certificate at the set key store path,
   * if one does not already exist. Generated certificate file is only
   * readable and writable by the owner of the server process.
   */
  static void generateEncryptionCertificateIfNotExists();

  /**
   * Extracts the public key from encryption certificate at the set key store path
   * and encrypts provided plain text using this key.
   *
   * @param plain_text - plain text that will be encrypted using public key from
   * encryption certificate
   * @return cipher text resulting from encryption
   */
  static std::string publicKeyEncrypt(const std::string& plain_text);

  /**
   * Extracts the private key from encryption certificate at the set key store path
   * and decrypts provided cipher text using this key.
   *
   * @param cipher_text - cipher text that will be decrypted using private key from
   * encryption certificate
   * @return plain text resulting from decryption
   */
  static std::string privateKeyDecrypt(const std::string& cipher_text);

  /**
   * Sets the key store path that will contain the certificate used for encryption
   * and decryption.
   *
   * @param key_store_path - path to key store
   */
  static void setKeyStorePath(const std::string& key_store_path) {
    key_store_path_ = key_store_path;
  }

 private:
  static std::string getCertificatePath();

  static std::string key_store_path_;
};
