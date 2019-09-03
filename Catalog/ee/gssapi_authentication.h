/*
 * Copyright 2018 OmniSci, Inc.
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
