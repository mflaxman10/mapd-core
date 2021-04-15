/*
 * Copyright 2017 MapD Technologies, Inc.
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

/*
 * @file    LeafHostInfo.h
 * @author  Alex Suhan <alex@mapd.com>
 * @brief   Information about leaf nodes and utilities to parse a cluster configuration
 * file.
 *
 * Copyright (c) 2016 MapD Technologies, Inc.  All rights reserved.
 */

#ifndef LEAFHOSTINFO_H
#define LEAFHOSTINFO_H

#include <cstdio>
#include <string>
#include <vector>
#include "Logger/Logger.h"

class Cluster;

enum class NodeRole { DbLeaf, String, Aggregator, Master };

class ReadOnlyFileStream {
 public:
  ReadOnlyFileStream(const std::string& file_path) {
    file_stream_ = fopen(file_path.c_str(), "r");
    CHECK(file_stream_);
  }

  ~ReadOnlyFileStream() { fclose(file_stream_); }

  std::FILE* getStream() const { return file_stream_; }

 private:
  std::FILE* file_stream_;
};

class LeafHostInfo {
 public:
  static constexpr bool default_with_keepalive = true;
  static constexpr unsigned default_connect_timeout = 20000;
  static constexpr unsigned default_recv_timeout = 300000;
  static constexpr unsigned default_send_timeout = 300000;

  explicit LeafHostInfo(const std::string& host,
                        const uint16_t port,
                        const NodeRole role,
                        const bool with_keepalive = default_with_keepalive,
                        const unsigned connect_timeout = default_connect_timeout,
                        const unsigned recv_timeout = default_recv_timeout,
                        const unsigned send_timeout = default_send_timeout,
                        const std::string& server_cert = "",
                        const std::string& ca_cert = "",
                        const std::string& nodeId = "")
      : host_(host)
      , port_(port)
      , role_(role)
      , with_keepalive_(with_keepalive)
      , connect_timeout_(connect_timeout)
      , recv_timeout_(recv_timeout)
      , send_timeout_(send_timeout)
      , server_cert_(server_cert)
      , ca_ref_cert_(ca_cert)
      , nodeId_(nodeId) {}

  const std::string& getHost() const { return host_; }
  void setHost(const std::string& new_host) { host_ = new_host; }

  const std::string& getNodeId() const { return nodeId_; }

  uint16_t getPort() const { return port_; }
  void setPort(uint16_t port) { port_ = port; }

  NodeRole getRole() const { return role_; }

  const bool getWithKeepAlive() const { return with_keepalive_; }
  const unsigned getConnectTimeout() const { return connect_timeout_; }
  const unsigned getRecvTimeout() const { return recv_timeout_; }
  const unsigned getSendTimeout() const { return send_timeout_; }
  const std::string& getSSLCertFile() const { return server_cert_; }
  const std::string& getCACertFile() const { return ca_ref_cert_; }

  static std::vector<LeafHostInfo> parseClusterConfig(const std::string& file_pathconst,
                                                      const bool with_keepalive,
                                                      const unsigned connect_timeout,
                                                      const unsigned recv_timeout,
                                                      const unsigned send_timeout,
                                                      const std::string& server_cert,
                                                      const std::string& ca_cert);

  std::string host_;
  uint16_t port_;
  NodeRole role_;
  bool with_keepalive_;
  unsigned connect_timeout_;
  unsigned recv_timeout_;
  unsigned send_timeout_;
  std::string server_cert_;
  std::string ca_ref_cert_;
  std::string nodeId_;
};

#endif  // LEAFHOSTINFO_H
