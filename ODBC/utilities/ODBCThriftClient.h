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

#pragma once

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/protocol/TJSONProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/THttpClient.h>
#include <thrift/transport/TSSLSocket.h>
#include <thrift/transport/TSocket.h>
#include <string>
#include "Shared/mapd_shared_ptr.h"

using namespace ::apache::thrift::transport;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

enum class ODBCThriftConnectionType { HTTPS, HTTP, BINARY, BINARY_SSL };

class ODBCThriftClientConnection {
 public:
  ODBCThriftClientConnection(const std::string& server_host,
                             const int port,
                             const ODBCThriftConnectionType conn_type,
                             bool skip_host_verify,
                             const std::string& ca_cert_name);

  ODBCThriftClientConnection(const std::string& server_host,
                             const int port,
                             const ODBCThriftConnectionType conn_type,
                             bool skip_host_verify,
                             std::unique_ptr<TSSLSocketFactory>& factory);

  mapd::shared_ptr<TProtocol> get_protocol();
  virtual ~ODBCThriftClientConnection();

 private:
  std::string server_host_;
  int port_;
  ODBCThriftConnectionType conn_type_;
  bool skip_host_verify_;
  std::string ca_cert_name_;
  bool using_X509_store_ = false;
  std::unique_ptr<TSSLSocketFactory> factory_;
  void initialize_tssl_factory();

  mapd::shared_ptr<TTransport> open_buffered_client_transport(
      const bool with_timeout = false,
      const unsigned connect_timeout = 0,
      const unsigned recv_timeount = 0,
      const unsigned send_timeout = 0);

  mapd::shared_ptr<TTransport> open_http_client_transport(bool with_timeout = false,
                                                          unsigned connect_timeout = 0,
                                                          unsigned recv_timeout = 0,
                                                          unsigned send_timeout = 0);
};
