/*
 * File:   PkiServer.cpp
 *
 */

#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include "Catalog/Catalog.h"
#include "PkiServer.h"
#include "Shared/Logger.h"

#if (OPENSSL_VERSION_NUMBER <= 0x10100000L) /* OpenSSL 1.1.0+ */
#define ASN1_STRING_get0_data(x) ASN1_STRING_data(x)
#endif

std::string get_subj_from_x509_name(X509_NAME* x509_name) {
  std::stringstream subject;
  char* n = X509_NAME_oneline(x509_name, NULL, 0);
  if (nullptr == n) {
    std::string err = "Error extracting SUBJ from X509 Cert";
    LOG(ERROR) << err;
    throw std::runtime_error(err);
  }
  subject << n;
  OPENSSL_free(n);
  return subject.str();
}

std::string cat_fields_from_subject(const std::vector<unsigned int>& nids,
                                    X509_NAME* subjectX509) {
  std::stringstream name;
  for (auto nid : nids) {
    int index = X509_NAME_get_index_by_NID(subjectX509, nid, -1);
    if (index == -1) {
      const char* sn = OBJ_nid2sn(nid);
      std::stringstream err;
      err << "Error unable to find NID [" << nid << ":" << sn << "] in subject of cert";
      LOG(ERROR) << err.str();
      throw std::runtime_error(err.str());
    }
    X509_NAME_ENTRY* entry = X509_NAME_get_entry(subjectX509, index);
    if (!entry) {
      const char* sn = OBJ_nid2sn(nid);
      std::stringstream err;
      err << "Error unable to find value for index[" << index << "]. NID [" << nid << ":"
          << sn << "] in subject of cert";
      LOG(ERROR) << err.str();
      throw std::runtime_error(err.str());
    }
    ASN1_STRING* asn1_string = X509_NAME_ENTRY_get_data(entry);
    if (asn1_string == nullptr) {
      const char* sn = OBJ_nid2sn(nid);
      std::stringstream err;
      err << "Error unable to extract ANS1 string for index[" << index << "]. NID ["
          << nid << ":" << sn << "] in subject of cert";
      LOG(ERROR) << err.str();
      throw std::runtime_error(err.str());
    }
    // ASN1_STRING_get0_data() returns an internal pointer to the data.
    // Since this is an internal pointer it should not be freed or modified in any way.
    const unsigned char* n = ASN1_STRING_get0_data(asn1_string);
    name << n;
  }
  return name.str();
}

std::string PkiServer::get_username_from_cert(X509* certificateX509) {
  std::stringstream user_name;
  X509_NAME* subjectX509 = X509_get_subject_name(certificateX509);

  if (subjectX509 == nullptr) {
    std::string err = "Error unable to extract subject from cert";
    LOG(ERROR) << err;
    throw std::runtime_error(err);
  }
  if (PkiServer::NID_store_static.size() == 0) {
    // The ALL options was taken - just grab the whole SUBJ
    return get_subj_from_x509_name(subjectX509);
  }
  return cat_fields_from_subject(PkiServer::NID_store_static, subjectX509);
}

X509_STORE_ptr PkiServer::x509_ca_store_static = nullptr;
std::vector<unsigned int> PkiServer::NID_store_static;
bool PkiServer::class_initialized = false;

#ifdef X509_CRL
void x509_CRL_deleter(X509_CRL* x509_crl) {
  if (x509_crl != nullptr) {
    X509_CRL_free(x509_crl);
  }
}

X509_CRL* create_CRL(std::string crl_filename) {
  BIO* bio = BIO_new_file(crl_filename.c_str(), "r");
  X509_CRL* crl = PEM_read_bio_X509_CRL(bio, nullptr, nullptr, nullptr);
  BIO_free(bio);
  return crl;
}
#endif

void x509_deleter(X509* x509) {
  if (x509 != nullptr) {
    X509_free(x509);
  }
}

void x509_store_deleter(X509_STORE* x509_store) {
  if (x509_store != nullptr) {
    X509_STORE_free(x509_store);
  }
}

X509* create_x509_from_file(std::string ca_filename) {
  // Note: the existence of ca_filename is checked in MapDServer.cpp
  FILE* fp = fopen(ca_filename.c_str(), "r");
  X509* x509 = PEM_read_X509(fp, nullptr, nullptr, nullptr);
  fclose(fp);
  return x509;
}

X509* create_x509_from_string(std::string cert) {
  BIO* bio_mem = BIO_new(BIO_s_mem());
  BIO_puts(bio_mem, cert.c_str());
  X509* x509 = PEM_read_bio_X509(bio_mem, nullptr, nullptr, nullptr);
  BIO_free(bio_mem);
  return x509;
}
PkiServer::PkiServer() : auth_meta_data_(nullptr), in_use_(false) {
  LOG(INFO) << "PKI authentication usage = " << in_use_;
}

void PkiServer::parse_nid_lst(const std::string& nid_lst,
                              std::vector<unsigned int>& nids) {
  std::vector<std::string> labels;
  if (!boost::iequals(nid_lst, "ALL")) {
    std::vector<std::string> error_labels;
    boost::split(labels, nid_lst, boost::is_any_of(";"));
    for (auto label : labels) {
      auto nid = OBJ_txt2nid(label.c_str());
      if (nid == NID_undef) {
        error_labels.push_back(label);
      } else {
        nids.push_back(nid);
      }
    }
    if (error_labels.size() > 0) {
      std::string err = "Error, invalid X509 subject fields [" +
                        boost::algorithm::join(error_labels, "|") + "] supplied in [" +
                        nid_lst + "]";
      LOG(ERROR) << err;
      throw std::runtime_error(err);
    }
  }
  LOG(INFO) << "PKI user id composed of the following X509 subj fields [" << nid_lst
            << "]";
}

void PkiServer::store_init(const std::string& ca_file, const std::string& nid_lst) {
  if (PkiServer::class_initialized) {
    return;
  }
  auto xxx = std::make_shared<std::mutex>();
  if (PkiServer::class_initialized) {
    return;
  }
  X509_STORE_ptr local_x509_ca_store =
      X509_STORE_ptr(X509_STORE_new(), x509_store_deleter);
  if (!local_x509_ca_store) {
    throw std::runtime_error("Error loading CA Store PKI auth.");
  }
  X509_LOOKUP* x509_lookup =
      X509_STORE_add_lookup(local_x509_ca_store.get(), X509_LOOKUP_file());
  if (!x509_lookup) {
    throw std::runtime_error("Error loading lookp from CA Store PKI auth.");
  }
  if (ca_file.empty()) {
    X509_LOOKUP_load_file(x509_lookup, nullptr, X509_FILETYPE_DEFAULT);
    LOG(INFO) << "PKI authentication Init using default CA" << ca_file;
  } else {
    if (!X509_LOOKUP_load_file(x509_lookup, ca_file.c_str(), X509_FILETYPE_PEM)) {
      std::string err("Error loading CA file [" + ca_file + "]");
      throw std::runtime_error(err);
    }
    LOG(INFO) << "PKI authentication Init using CA from " << ca_file;
  }
  PkiServer::x509_ca_store_static = std::move(local_x509_ca_store);
  parse_nid_lst(nid_lst, PkiServer::NID_store_static);
  PkiServer::class_initialized = true;
}

PkiServer::PkiServer(const AuthMetadata& auth_meta_data)
    : auth_meta_data_(&auth_meta_data), in_use_(auth_meta_data.pki_db_client_auth) {
  if (!in_use_) {
    return;
  }
  PkiServer::store_init(auth_meta_data_->ca_file_name,
                        auth_meta_data_->pki_db_client_auth_x509_subj_fields);

  LOG(INFO) << "PKI being used for Authentication";
#ifdef X509_CRL
  x509_crl_ = X509_CRL_ptr(create_CRL(auth_meta_data_->crl_file_name), x509_CRL_deleter);
  x509_ = X509_ptr(create_x509_from_file(auth_meta_data_->ca_file_name), x509_deleter);
  EVP_PKEY* ikey = X509_get_pubkey(x509_.get());
  if (!X509_CRL_verify(x509_crl_.get(), ikey)) {
    std::string err("Supplied CA [" + auth_meta_data_->ca_file_name +
                    "] does not match crl [" + auth_meta_data_->crl_file_name);
    throw std::runtime_error(err);
  }
#endif
}

bool PkiServer::inUse() const {
  return in_use_;
}

void PkiServer::validate_certificate(const std::string& pki_cert,
                                     std::string& user_name) {
  if (pki_cert.empty()) {
    throw std::runtime_error("Invalid credentials. pki_cert empty");
  }
  X509_ptr client_cert = X509_ptr(create_x509_from_string(pki_cert), x509_deleter);
  if (!client_cert) {
    throw std::runtime_error("Invalid PKI cert credentials. Unable to extract X509 cert");
  }
  user_name = get_username_from_cert(client_cert.get());
  if (user_name == OMNISCI_ROOT_USER) {
    throw std::runtime_error("PKI authentication not allowed for user " + user_name);
  }
  LOG(INFO) << "PKI authenticating [" << user_name << "]";
  X509_STORE_CTX* csc = X509_STORE_CTX_new();
  if (!X509_STORE_CTX_init(
          csc, PkiServer::x509_ca_store_static.get(), client_cert.get(), nullptr)) {
    std::string err("X509_STORE_CTX init failed");
    throw std::runtime_error(err);
  }
  int i = X509_verify_cert(csc);
  if (i > 0 && X509_STORE_CTX_get_error(csc) == X509_V_OK) {
    LOG(INFO) << "PKI for " << user_name << " validated by CA";
  } else {
    LOG(ERROR) << "PKI for " << user_name << " rejected by CA";
    throw std::runtime_error("Invalid PKI cert credentials.");
  }

#ifdef X509_CRL
  ASN1_INTEGER* serial = X509_get_serialNumber(x509_.get());
  STACK_OF(X509_REVOKED)* revoked_list = x509_crl_->crl->revoked;
  for (int j = 0; j < sk_X509_REVOKED_num(revoked_list); j++) {
    X509_REVOKED* entry = sk_X509_REVOKED_value(revoked_list, j);
    if (entry->serialNumber->length == serial->length) {
      if (memcmp(entry->serialNumber->data, serial->data, serial->length) == 0) {
        std::string err("Supplied client certificate revoked");
        throw std::runtime_error(err);
      }
    }
  }
#endif  // X509_CRL
}

using EVP_PKEY_ptr = std::unique_ptr<EVP_PKEY, std::function<void(EVP_PKEY*)>>;
void free_evp(EVP_PKEY* pkey) {
  if (nullptr != pkey) {
    EVP_PKEY_free(pkey);
  }
}

using RSA_ptr = std::unique_ptr<RSA, std::function<void(RSA*)>>;
void free_rsa(RSA* rsa) {
  if (nullptr != rsa) {
    RSA_free(rsa);
  }
}
#include "Shared/base64.h"
void PkiServer::encrypt_session(const std::string& pki_cert, std::string& session) {
  if (pki_cert.empty()) {
    throw std::runtime_error("Invalid key. pki_cert empty");
  }
  X509_ptr x509 = X509_ptr(create_x509_from_string(pki_cert), x509_deleter);

  if (!x509) {
    // Quietly return as may be ldap or saml
    LOG(INFO) << "pki not encrypting session id";
    return;
  }
  EVP_PKEY_ptr pkey = EVP_PKEY_ptr(X509_get_pubkey(x509.get()), free_evp);

  if (!pkey) {
    throw std::runtime_error(
        "Invalid PKI cert credentials. Unable to extract EVPPKEY public key");
  }

  RSA_ptr rsa = RSA_ptr(EVP_PKEY_get1_RSA(pkey.get()), free_rsa);

  if (!rsa) {
    throw std::runtime_error(
        "Invalid PKI cert credentials. unable to extrace RSA public key");
  }
  int encrypted_length = RSA_size(rsa.get());
  // RSA_public_encrypt()
  std::vector<unsigned char> e_text(encrypted_length);
  int e_size = RSA_public_encrypt(session.length(),
                                  (unsigned char*)(session.c_str()),
                                  &e_text[0],
                                  rsa.get(),
                                  RSA_PKCS1_PADDING);
  session.assign(e_text.begin(), e_text.begin() + e_size);
  session = mapd::encode_base64(session);
}
