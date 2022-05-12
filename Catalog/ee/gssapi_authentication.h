/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#ifndef OMNISCI_GSSAPI_AUTHENTICATION_H
#define OMNISCI_GSSAPI_AUTHENTICATION_H
#include <functional>
#include <memory>
#include <string>
#include "Catalog/AuthMetadata.h"

class LGSS;
class GSS_Client {
  enum class Gss_state { HANDSHAKE_COMPLETE, CONTIUNE_HANDSHAKE };

 public:
  GSS_Client(const std::string& user_name, const std::string& service);
  ~GSS_Client();
  Gss_state init_context(const std::string& intoken, std::string& outoken);

 private:
  std::unique_ptr<LGSS> lgss_;
};

class GSS_Server {
 public:
  GSS_Server(const AuthMetadata& authMetadata);
  bool init_context(const std::string& intoken,
                    std::string& outoken,
                    std::string& username);

  ~GSS_Server();

 private:
  std::unique_ptr<LGSS> lgss_;
  bool initialize_;
};
#endif  // OMNISCI_GSSAPI_AUTHENTICATION_H
