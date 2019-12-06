/*
 *
 * PkiServer.h
 */
#pragma once
#include <functional>
#include <memory>

#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include "Catalog/AuthMetadata.h"

using X509_STORE_ptr = std::unique_ptr<X509_STORE, std::function<void(X509_STORE*)>>;
#ifdef X509_CRL
using X509_CRL_ptr = std::unique_ptr<X509_CRL, std::function<void(X509_CRL*)>>;
#endif
using X509_ptr = std::unique_ptr<X509, std::function<void(X509*)>>;
class PkiServer {
 public:
  PkiServer();
  PkiServer(const AuthMetadata& auth_meta_data);
  bool inUse() const;
  void validate_certificate(const std::string& pki_cert, std::string& common_name);
  void encrypt_session(const std::string& pki_cert, std::string& session);

 private:
  static X509_STORE_ptr x509_ca_store_static;
#ifdef X509_CRL
  X509_CRL_ptr x509_crl_;
#endif
  X509_ptr x509_;
  const AuthMetadata* auth_meta_data_;
  bool in_use_ = false;
  static void store_init(const std::string& caname);
};
