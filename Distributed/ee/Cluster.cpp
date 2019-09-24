/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.cpp
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */

#if defined(HAVE_DISTRIBUTED_5_0)

#include "Cluster.h"
#include <algorithm>
#include <boost/algorithm/string.hpp>
#include <boost/asio.hpp>
#include <boost/filesystem.hpp>
#include <boost/system/config.hpp>
#include <boost/system/error_code.hpp>
#include <future>
#include <iostream>
#include <sstream>
#include "ThriftHandler/MapDHandler.h"
#include "libjwt.hpp"

namespace Distributed {

extern "C" void etcd_onLeader_thunk(void* self_go) {
  Distributed::Etcd* self = reinterpret_cast<Distributed::Etcd*>(self_go);
  CHECK(self);
  self->onCurrentAggregatorThunk();
}

extern "C" void etcd_onMemberUpdate_thunk(void* self_go,
                                          char* name_cstr,
                                          char* hostip_cstr,
                                          int etcd_port) {
  std::string name(name_cstr);
  std::string hostip(hostip_cstr);
  Distributed::Etcd* self = reinterpret_cast<Distributed::Etcd*>(self_go);
  CHECK(self);
  self->onMemberUpdatedThunk(name, hostip, etcd_port);
}

void Etcd::onCurrentAggregatorThunk() {
  onCurrentAggregator();
}

void Etcd::onMemberUpdatedThunk(const std::string& name,
                                const std::string& host_ip,
                                int etcd_port) {
  auto omnisci_port = convertToOmnisciPort(etcd_port);

  auto node_id_euqals = [name](const LeafHostInfo& h) { return name == h.getNodeId(); };
  auto leaf_host_info =
      std::find_if(std::begin(nodes_), std::end(nodes_), node_id_euqals);
  if (nodes_.end() != leaf_host_info) {
    LeafHostInfo& host_info = (*leaf_host_info);
    host_info.setHost(host_ip);
    host_info.setPort(omnisci_port);
    onMemberUpdated(host_info);
  } else {
    LOG(FATAL) << "Member update failed, member not found " << name << ", " << host_ip
               << ":" << etcd_port;
  }
}

namespace {
GoString etcd_to_gostring(const std::string& str) {
  GoString returns;
  returns.p = str.c_str();
  returns.n = GoInt(str.size());
  return returns;
}

std::string etcd_to_std_string(char* go_str) {
  std::string returns(go_str);
  return returns;
}

};  // namespace

void Etcd::onCurrentAggregator() {
  // This was geenrating exeptions and exit
  // Due to boost log TLS not being set
  // golanch code runs its thread and this causes problems
  // The solution was not to make the Cluster a static variable.
  // It is probably a defect much lower level
  LOG(INFO) << "Became Aggregator";
  current_aggregator_ = true;
}

void Etcd::onMemberUpdated(const LeafHostInfo& host_info) {
  LOG(INFO) << "Etcd::member_updated " << host_info.getNodeId() << " "
            << host_info.getHost() << ":" << host_info.getPort();
}

void Etcd::init(const std::string& name,
                std::vector<LeafHostInfo>& nodes,
                const std::vector<std::string>& host_names) {
  name_ = name;
  initial_peer_urlsmap_ = createInitialUrlmap(nodes, host_names);
}

bool Etcd::start(const std::string& base_path,
                 const std::string& aggregator_name,
                 const std::string& host_ip) {
  // Keep str's around that are passed to golang
  base_path_ = base_path;
  host_ip_ = host_ip;
  aggregator_name_ = aggregator_name;

  GoString base_path_str = etcd_to_gostring(base_path_);
  GoString name_str = etcd_to_gostring(name_);
  GoString initial_peer_urlsmap_str = etcd_to_gostring(initial_peer_urlsmap_);
  GoString host_ip_str = etcd_to_gostring(host_ip_);
  GoString aggregator_name_str = etcd_to_gostring(aggregator_name_);

  bool started = etcd_start(base_path_str,
                            aggregator_name_str,
                            this,
                            name_str,
                            initial_peer_urlsmap_str,
                            host_ip_str);

  return started;
}

Etcd::~Etcd() {
  etcd_destructor();
}

void Etcd::notifyMemberStarted() {
  etcd__member_started();
}

bool Etcd::currentAggregator() const {
  return current_aggregator_;
}

bool Etcd::isEndpointRunning(const std::string& name) {
  GoString name_str = etcd_to_gostring(name);
  GoString initial_peer_urlsmap_str = etcd_to_gostring(initial_peer_urlsmap_);

  return etcd_is_endpoint_running(name_str, initial_peer_urlsmap_str);
}

std::string Etcd::getCurrentMemberIp(const std::string& name) {
  GoString name_str = etcd_to_gostring(name);

  auto returns_str = etcd_get_current_member_ip(name_str);

  return etcd_to_std_string(returns_str);
}

uint16_t Etcd::getCurrentMemberPort(const std::string& name) {
  GoString name_str = etcd_to_gostring(name);

  auto returns = etcd_get_current_member_port(name_str);

  return returns;
}

bool Etcd::updateMember(const std::string& host_name, int port) {
  GoString name_str = etcd_to_gostring(name_);
  GoString initial_peer_urlsmap_str = etcd_to_gostring(initial_peer_urlsmap_);
  GoString host_name_str = etcd_to_gostring(host_name);
  std::string port_s =
      convertToEtcdPort(port);  // Keep str around for the duration of golang call
  GoString port_str = etcd_to_gostring(port_s);

  bool updated =
      etcd_update_member(name_str, initial_peer_urlsmap_str, host_name_str, port_str);

  return updated;
}
std::string Etcd::name() {
  return name_;
}
std::string Etcd::initialPeerUrlsmap() {
  return initial_peer_urlsmap_;
}

std::string Etcd::convertToEtcdPort(int omnisci_port) {
  std::string returns = std::to_string(omnisci_port - 1);
  return returns;
}

int Etcd::convertToOmnisciPort(int etcd_port) {
  int returns = etcd_port + 1;
  return returns;
}

std::string Etcd::createInitialUrlmap(std::vector<LeafHostInfo>& nodes,
                                      const std::vector<std::string>& host_names) {
  std::stringbuf buffer;
  std::ostream os(&buffer);
  size_t next_host_name = 0;

  auto append_node = [&os, &host_names, &next_host_name](LeafHostInfo& node,
                                                         bool prepend_comma) -> void {
    std::string host(node.getHost());
    // Assign a host name from the list
    if (host.empty()) {
      host = host_names[next_host_name];
      next_host_name = (next_host_name + 1) % host_names.size();
      node.setHost(host);
    }
    const int port = node.getPort();

    const auto nodeId = node.getNodeId();

    auto etcd_port = convertToEtcdPort(port);

    if (prepend_comma) {
      os << ",";
    }
    os << nodeId << "=http://" << host << ":" << etcd_port;
  };

  for (auto nodes_itr = std::begin(nodes); nodes_itr != std::end(nodes); nodes_itr++) {
    bool prepend_comma = nodes_itr != std::begin(nodes);
    append_node(*nodes_itr, prepend_comma);
  }
  return buffer.str();
};

Cluster* Cluster::instance() {
  return Cluster::instance_;
}

void Cluster::init(const std::string& name,
                   std::vector<LeafHostInfo>& nodes,
                   const std::vector<std::string>& host_names) {
  Etcd::init(name, nodes, host_names);
}

void Cluster::start(std::string& base_path, std::vector<LeafHostInfo>& nodes) {
  auto agg_equals = [](const LeafHostInfo& h) {
    return h.getRole() == NodeRole::Aggregator;
  };
  auto agg_host_itr = std::find_if(std::begin(nodes), std::end(nodes), agg_equals);
  if (nodes.end() != agg_host_itr) {
    auto& agg_host = (*agg_host_itr);

    auto& host = nodes[getHostinfoIndex(Etcd::name(), nodes)];

    std::string host_ip = getHostip(boost::asio::ip::host_name());
    host.setHost(host_ip);

    started_ = Etcd::start(base_path, agg_host.getNodeId(), host.getHost());
    if (!started_) {
      waitForFailure(base_path, agg_host.getNodeId(), host);
    };

    // TODO Use a single place for the LeafHostInfo array
    // They are replicated in 3 other places at this time
    updateNodes(nodes);  // Teh caller also uses this updated info
    nodes_ = nodes;

    if (agg_host.getNodeId() == name_) {
      waitAllLeaves();
    }
  }
}

void Cluster::waitAllLeaves() {
  bool all_running = true;

  do {
    all_running = true;
    for (const auto& node : nodes_) {
      bool node_running = isEndpointRunning(node.getNodeId());
      if (!node_running) {
        LOG(INFO) << "Waiting " << node.getNodeId() << " to run ";
      }
      all_running = all_running && node_running;
    }
  } while (!all_running);
}

void Cluster::updateNodes(std::vector<LeafHostInfo>& nodes) {
  for (auto& node : nodes) {
    auto ip = Etcd::getCurrentMemberIp(node.getNodeId());
    node.setHost(ip);
    auto port = Etcd::getCurrentMemberPort(node.getNodeId());
    node.setPort(port);
    LOG(INFO) << "Node updated " << node.getNodeId() << "," << node.getHost() << ":"
              << node.getPort();
  }
}

bool Cluster::started() {
  return (started_);
}

void Cluster::notifyMemberStarted() {
  if (started_ && !member_started_) {
    // Update the member so that the other members can reconfigure
    int idx = getHostinfoIndex(name_, nodes_);
    if (idx >= 0) {
      std::string host_ip = nodes_[idx].getHost();

      // Wait until update succeeds
      for (bool updated = false; !updated;
           updated = updateMember(host_ip, nodes_[idx].getPort())) {
        LOG(INFO) << "Member started " << Etcd::name() << " " << host_ip << ":"
                  << nodes_[idx].getPort();
      };
    };
    Etcd::notifyMemberStarted();
    member_started_ = true;
  } else {
    CHECK(false);
  }
}

bool Cluster::memberStarted() {
  return member_started_;
}

const std::vector<LeafHostInfo>& Cluster::getNodes() {
  return (nodes_);
}

bool Cluster::waitForFailure(const std::string& base_path,
                             const std::string& aggregator_name,
                             const LeafHostInfo& host) {
  while (!started_) {
    LOG(INFO) << "Waiting to replace " << Etcd::name();
    std::this_thread::sleep_for(std::chrono::seconds(1));
    if (!Etcd::isEndpointRunning(name_)) {
      started_ = Etcd::start(base_path, aggregator_name, host.getHost());
    };
  }

  return started_;
}

#define DISTRIBUTED_NEW_5_TEST false

std::string Cluster::getHostip(const std::string& host_name) {
  std::string returns;

#if (DISTRIBUTED_NEW_5_TEST)

  const std::string name = Etcd::get_name();
  const std::string initial_peer_urlsmap = Etcd::get_initial_peer_urlsmap();

  // Generate a loopback address 127.0.0.[...]
  // partitioned by name index,
  // Use for the development purposes for a cluster on the local machine

  returns = "127.0.0.";

  static uint index = 0;

  const uint range = 10;
  index = (index + 1) % range;
  uint index_plus_2 = index + 2;

  uint partition = 0;
  auto pos = initial_peer_urlsmap.find(name);

  if (std::string::npos != pos) {
    auto prev = initial_peer_urlsmap.substr(0, pos);
    const std::string seperator(",");
    for (size_t n = 0; n < prev.length(); n++) {
      if (seperator[0] == prev[n]) {
        partition++;
      }
    }
  } else {
    CHECK(false);
  }
  std::string suffix(std::to_string(partition * range + index_plus_2));
  returns += suffix;

#else

  boost::asio::io_service io_service;

  boost::asio::ip::tcp::resolver resolver(io_service);
  boost::asio::ip::tcp::resolver::query query(host_name, "");

  try {
    boost::asio::ip::tcp::resolver::iterator it = resolver.resolve(query);
    boost::asio::ip::tcp::endpoint endpoint = *it;

    returns = endpoint.address().to_string();

  } catch (boost::system::system_error& err) {
    // Ignore the name resolution exception
    // The caller does not case for the exact reason of failure
    // It just ccares nresolved iby checking an empty string
  }

#endif

  return returns;
}

void Cluster::validateNode(const std::string& node_id,
                           const std::vector<LeafHostInfo>& hosts,
                           const bool dynamic,
                           const std::vector<std::string>& host_names) {
  if (dynamic) {
    int host_idx = Distributed::Cluster::getHostinfoIndex(node_id, hosts);
    if (host_idx > 0) {
      auto& host = hosts[host_idx];
      if (!host.getHost().empty()) {
        auto host_name = boost::asio::ip::host_name();
        const std::string localhost("localhost");
        if (host.getHost() != boost::asio::ip::host_name()) {
          std::stringstream err_msg;
          err_msg << "The node " << node_id << "can't start at " << host_name
                  << " , only at " << host.getHost();
          throw std::runtime_error(err_msg.str());
        }
      }
    }
  }
  // Static nodes are always valid, prefer the same behaviour as before
}

void Cluster::validateConfig(const std::vector<LeafHostInfo>& hosts,
                             const bool dynamic,
                             const std::vector<std::string>& host_names) {
  if (hosts.empty()) {
    throw std::runtime_error("Hostnames can't be empty");
  }

  if (getHostip(boost::asio::ip::host_name()).empty()) {
    throw std::runtime_error("Host IP did not resolve");
  }

  for (auto host_name : host_names) {
    if (getHostip(host_name).empty()) {
      throw std::runtime_error("Host " + host_name + " did not resolve");
    }
  }

  bool has_aggregator = false;
  for (auto& host : hosts) {
    if (host.getRole() == NodeRole::Aggregator) {
      has_aggregator = true;
      break;
    }
  }
  if (!has_aggregator) {
    throw std::runtime_error("Aggregator is not defined");
  }

  if (dynamic) {
    validateDynamicConfig(hosts, dynamic, host_names);
  } else {
    validateStaticConfig(hosts, dynamic, host_names);
  }
}

void Cluster::validateDynamicConfig(const std::vector<LeafHostInfo>& hosts,
                                    const bool dynamic,
                                    const std::vector<std::string>& host_names) {
  if (host_names.size() == 0) {
    throw std::runtime_error("Host names can't be empty");
  }

  for (const auto& host : hosts) {
    if (host.getNodeId().empty()) {
      throw std::runtime_error("Every node should have a node id ");
    }
  }
  {
    std::vector<std::string> node_ids;
    for (const auto& host : hosts) {
      auto node_id = host.getNodeId();
      auto itr = std::find(std::begin(node_ids), std::end(node_ids), node_id);
      if (itr != std::end(node_ids)) {
        throw std::runtime_error("Duplicate node id " + node_id);
      } else {
        node_ids.emplace_back(node_id);
      };
    };
  }

  for (const auto& host : hosts) {
    auto host_name = host.getHost();
    auto itr = std::find(std::begin(host_names), std::end(host_names), host_name);
    if (itr == std::end(host_names)) {
      throw std::runtime_error("Host " + host_name + " not found in the hostnames list");
    }
  }

  // Check max(distinct(port)) <= host_names.size() for when hostname is not given
  // Otherwise the config does not have enough ports to start the cluster
  class PortCount {
   public:
    PortCount(int port) {
      port_ = port;
      count_ = 0;
    }
    int port_;
    uint count_;
  };
  std::vector<PortCount> ports_count;

  for (const auto& host : hosts) {
    if (host.getHost().empty()) {
      auto port = host.getPort();
      auto port_equal = [&port](PortCount& p_c) -> bool { return (p_c.port_ == port); };

      auto item =
          std::find_if(std::begin(ports_count), std::end(ports_count), port_equal);
      if (item != std::end(ports_count)) {
        (*item).count_++;
      } else {
        ports_count.emplace_back(port);
      }
    }
  }

  auto port_count_comp = [](const PortCount& l, const PortCount& r) -> bool {
    return (l.count_ < r.count_);
  };
  auto max_el_itr =
      std::max_element(std::begin(ports_count), std::end(ports_count), port_count_comp);
  if (std::end(ports_count) != max_el_itr && (*max_el_itr).count_ > host_names.size()) {
    auto& max_el = (*max_el_itr);
    throw std::runtime_error("Not enough hosts for port " + std::to_string(max_el.port_) +
                             " , count " + std::to_string(max_el.count_) +
                             " , cluster size " + std::to_string(host_names.size()));
  }
  // TODO Check host_name port collusion
}

void Cluster::validateStaticConfig(const std::vector<LeafHostInfo>& hosts,
                                   const bool dynamic,
                                   const std::vector<std::string>& host_names) {
  for (auto hosts_itr = std::begin(hosts); hosts_itr != std::end(hosts); hosts_itr++) {
    const auto& host = *hosts_itr;
    if (host.getHost().empty()) {
      throw std::runtime_error(
          "Node " + host.getNodeId() +
          " should have a hostname for static cluster configuration");
    }
  }
}

size_t Cluster::getHostinfoIndex(const std::string& name,
                                 const std::vector<LeafHostInfo>& hosts) {
  size_t hostinfo_index = -1;

  for (size_t n = 0; n < hosts.size(); n++) {
    if (hosts[n].getNodeId() == name) {
      hostinfo_index = n;
      break;
    }
  }
  return hostinfo_index;
}

Cluster* Cluster::instance_ = nullptr;

};  // namespace Distributed

#endif
