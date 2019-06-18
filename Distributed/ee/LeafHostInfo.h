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

#include <string>
#include <vector>

enum class NodeRole { DbLeaf, String };

class LeafHostInfo {
 public:
  LeafHostInfo(const std::string& host,
               const uint16_t port,
               const NodeRole role,
               const unsigned connect_timeout,
               const unsigned recv_timeout,
               const unsigned send_timeout,
               const std::string& ca_cert)
      : host_(host)
      , port_(port)
      , role_(role)
      , connect_timeout_(connect_timeout)
      , recv_timeout_(recv_timeout)
      , send_timeout_(send_timeout)
      , ca_cert_(ca_cert) {}

  LeafHostInfo(const std::string& host, const uint16_t port, const NodeRole role)
      : host_(host), port_(port), role_(role) {}

  const std::string& getHost() const { return host_; }

  uint16_t getPort() const { return port_; }

  NodeRole getRole() const { return role_; }

  const unsigned getConnectTimeout() const { return connect_timeout_; }
  const unsigned getRecvTimeout() const { return recv_timeout_; }
  const unsigned getSendTimeout() const { return send_timeout_; }
  const std::string& getSSLCertFile() const { return ca_cert_; }

  static std::vector<LeafHostInfo> parseClusterConfig(const std::string& file_pathconst,
                                                      unsigned connect_timeout,
                                                      const unsigned recv_timeout,
                                                      const unsigned send_timeout,
                                                      const std::string& ca_cert);

 private:
  std::string host_;
  uint16_t port_;
  NodeRole role_;
  unsigned connect_timeout_;
  unsigned recv_timeout_;
  unsigned send_timeout_;
  std::string ca_cert_;
};

#endif  // LEAFHOSTINFO_H
