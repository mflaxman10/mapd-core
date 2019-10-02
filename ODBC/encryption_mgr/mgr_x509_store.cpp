#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifdef WIN32
#include <Windows.h>
#include <wincrypt.h>
#endif
#include <openssl/err.h>
#include <array>
#include <functional>
#include <string>
#include "UltraLight.h"
#include "encryption_mgr/mgr_x509_store.h"

using namespace Simba::UltraLight;
using X509_STORE_ptr = std::unique_ptr<X509_STORE, std::function<void(X509_STORE*)>>;

void x509_STORE_deleter(X509_STORE* x509_store) {
  if (x509_store != nullptr) {
    X509_STORE_free(x509_store);
  }
}

using X509_ptr = std::unique_ptr<X509, std::function<void(X509*)>>;
void x509_deleter(X509* x509) {
  if (x509 != nullptr) {
    X509_free(x509);
  }
}

void throw_error(unsigned long err) {
  std::array<char, 256> err_buff;
  ERR_error_string_n(err, &err_buff[0], err_buff.size());
  auto end_index = std::find(err_buff.begin(), err_buff.end(), '\0');
  std::wstring err_message(err_buff.begin(), end_index);
  ULTHROW1(DIAG_INVALID_AUTH_SPEC, L"OMInvalidRootCert", err_message);
}

using HCERTSTORE_ptr = std::unique_ptr<void, std::function<void(void*)>>;
void hcertstore_deleter(void* h_store) {
  if (h_store != nullptr) {
    CertCloseStore(h_store, 0);
  }
}

using CERT_CONTEXT_ptr =
    std::unique_ptr<CERT_CONTEXT, std::function<void(CERT_CONTEXT*)>>;
void cert_context_deleter(CERT_CONTEXT* context) {
  if (context != nullptr) {
    CertFreeCertificateContext(context);
  }
}

X509_STORE_ptr windows_cert_reader() {
  X509_STORE_ptr x509_store = X509_STORE_ptr(X509_STORE_new(), x509_STORE_deleter);
  // Make sure the global error queue is empty.
  ERR_clear_error();

  HCERTSTORE_ptr hp =
      HCERTSTORE_ptr(CertOpenSystemStore(NULL, L"ROOT"), hcertstore_deleter);

  if (!hp.get()) {
    return nullptr;
  }

  PCCERT_CONTEXT pContext = NULL;
  while (pContext = CertEnumCertificatesInStore(hp.get(), pContext)) {
    // CertEnumCertifcatesInStore frees the CERT_CONTEXT passed by pContext and assigning
    // the next CERT_CONTEXT.
    // Create  unique X509_ptr based on pContext using the OpenSSL function d2i_X509.
    X509_ptr x509_cert =
        X509_ptr(d2i_X509(NULL,
                          (const unsigned char**)&pContext->pbCertEncoded,
                          pContext->cbCertEncoded),
                 x509_deleter);

    if (x509_cert.get()) {
      // Add the x509 cert to the OpenSSL X509_STORE.
      int rc = X509_STORE_add_cert(x509_store.get(), x509_cert.get());
      if (rc != 1) {
        // if an error is reported it is important to
        // empty the global OpenSSL error queue to prevent subsequent
        // checks reporting incorrect errors.
        unsigned long err = ERR_get_error();
        unsigned long err_lib = ERR_GET_LIB(err);
        unsigned long err_reason = ERR_GET_REASON(err);
        // duplicate certs are okay - carry on.
        if (err_lib == ERR_LIB_X509 && err_reason != X509_R_CERT_ALREADY_IN_HASH_TABLE) {
          CertFreeCertificateContext(pContext);
          throw_error(err);
        }
      }
    } else {
      CertFreeCertificateContext(pContext);
      throw_error(ERR_get_error());
    }
  }
  CertFreeCertificateContext(pContext);
  return x509_store;
}
