/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#include <functional>
#include <memory>

#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include "Catalog/AuthMetadata.h"
#include "Shared/ee/OpenSSLTypes.h"

class PkiServer {
 public:
  PkiServer();
  PkiServer(const AuthMetadata& auth_meta_data);
  bool inUse() const;
  void validate_certificate(const std::string& pki_cert, std::string& common_name);
  void encrypt_session(const std::string& pki_cert, std::string& session);

 private:
  static X509_STORE_ptr x509_ca_store_static;
  static std::vector<unsigned int> NID_store_static;
  static bool class_initialized;
#ifdef X509_CRL
  X509_CRL_ptr x509_crl_;
#endif
  X509_ptr x509_;
  const AuthMetadata* auth_meta_data_;
  bool in_use_ = false;
  std::string get_username_from_cert(X509* certificateX509);
  static void store_init(const std::string& caname, const std::string& nid_lst);
  static void parse_nid_lst(const std::string& nid_lst, std::vector<unsigned int>& nids);
};
