#pragma once

#include <openssl/ssl.h>
using X509_STORE_ptr = std::unique_ptr<X509_STORE, std::function<void(X509_STORE*)>>;
X509_STORE_ptr windows_cert_reader();
