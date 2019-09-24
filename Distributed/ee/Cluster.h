/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.h
 * @author
 *
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */

#ifndef CLUSTER_H
#define CLUSTER_H

#if defined(HAVE_DISTRIBUTED_5_0)

#include <vector>
#include "LeafHostInfo.h"

#include "ClusterOptions.h"
#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace Distributed {

class Etcd {
 public:
  // TODO Try to make these not-public, for now they can't be
  // because they are called via extern "C" functions that can't be made "friend"
  // It may not be doable because of cgo limitation
  void onCurrentAggregatorThunk();
  void onMemberUpdatedThunk(const std::string& name,
                            const std::string& host_ip,
                            int port);

 protected:
  virtual void onCurrentAggregator();
  virtual void onMemberUpdated(const LeafHostInfo& host_info) = 0;

  void init(const std::string& name,
            std::vector<LeafHostInfo>& nodes,
            const std::vector<std::string>& host_names);

  bool start(const std::string& base_path,
             const std::string& aggregator_name,
             const std::string& host_ip);
  virtual ~Etcd();

  bool currentAggregator() const;
  bool isEndpointRunning(const std::string& name);
  // Used during the startup to get updated member info
  std::string getCurrentMemberIp(const std::string& name);
  uint16_t getCurrentMemberPort(const std::string& name);

  bool updateMember(const std::string& host_name, int omnisci_port);
  void notifyMemberStarted();
  std::string name();
  std::string initialPeerUrlsmap();

  volatile bool current_aggregator_ = false;

  std::string initial_peer_urlsmap_;
  std::string name_;

  static std::string createInitialUrlmap(std::vector<LeafHostInfo>& nodes,
                                         const std::vector<std::string>& host_names);

  // TODO Use port-1 for etcd "base" port for now
  // etcd usess 2 ports total, we make it use "base"
  // The golang code then chooses base-1
  static std::string convertToEtcdPort(int omnisci_port);
  static int convertToOmnisciPort(int etcd_port);
  // Golang expect strings to be kept around, for keeping the ones passed to it
  std::string base_path_;
  std::string host_ip_;
  std::string aggregator_name_;
  std::vector<LeafHostInfo> nodes_;
};

class Cluster : protected Etcd {
 public:
  static Cluster* instance();
  void init(const std::string& name,
            std::vector<LeafHostInfo>& nodes,
            const std::vector<std::string>& host_names);
  void start(std::string& base_path, std::vector<LeafHostInfo>& nodes);
  bool started();
  bool memberStarted();

  const std::vector<LeafHostInfo>& getNodes();
  void notifyMemberStarted();
  bool hasNode(const std::string& name, const LeafHostInfo& host);
  const LeafHostInfo& getAggregator() const;

  static size_t getHostinfoIndex(const std::string& name,
                                 const std::vector<LeafHostInfo>& hosts);
  static void validateConfig(const std::vector<LeafHostInfo>& hosts,
                             const bool dynamic,
                             const std::vector<std::string>& host_names);
  static void validateNode(const std::string& node_id,
                           const std::vector<LeafHostInfo>& hosts,
                           const bool dynamic,
                           const std::vector<std::string>& host_names);

  void waitAllLeaves();

 protected:
  Cluster() {
    if (Cluster::instance_ != nullptr) {
      throw std::runtime_error("Cluster can't be instantiated more than once");
    };
    Cluster::instance_ = this;
  }
  virtual ~Cluster() { Cluster::instance_ = nullptr; }

  static void validateDynamicConfig(const std::vector<LeafHostInfo>& hosts,
                                    const bool dynamic,
                                    const std::vector<std::string>& host_names);

  static void validateStaticConfig(const std::vector<LeafHostInfo>& hosts,
                                   const bool dynamic,
                                   const std::vector<std::string>& host_names);

  bool waitForFailure(const std::string& base_path,
                      const std::string& aggregator_name,
                      const LeafHostInfo& host);

  void updateNodes(std::vector<LeafHostInfo>& nodes);

  static std::string getHostip(const std::string& host_name);

  bool started_ = false;
  bool member_started_ = false;

  static Cluster* instance_;
};

};  // namespace Distributed

#endif
#endif
