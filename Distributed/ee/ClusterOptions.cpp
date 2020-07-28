/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.cpp
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */
#if defined(HAVE_DISTRIBUTED_5_0)

#include "ClusterOptions.h"
#include <rapidjson/filereadstream.h>
#include <algorithm>
#include <boost/asio.hpp>
#include <boost/filesystem.hpp>
#include <fstream>
#include "Cluster.h"
#include "iostream"
#include "rapidjson/schema.h"
#include "rapidjson/stringbuffer.h"

namespace Distributed {

void RapidJsonDeserializer::storeProperty(const rapidjson::Value& obj,
                                          const std::string& prop_name,
                                          unsigned& prop) {
  if (obj.HasMember(prop_name)) {
    prop = obj[prop_name].GetInt();
  }
};

void RapidJsonDeserializer::storeProperty(const rapidjson::Value& obj,
                                          const std::string& prop_name,
                                          bool& prop)

{
  if (obj.HasMember(prop_name)) {
    prop = obj[prop_name].GetBool();
  }
}

void RapidJsonDeserializer::storeProperty(const rapidjson::Value& obj,
                                          const std::string& prop_name,
                                          std::string& prop)

{
  if (obj.HasMember(prop_name)) {
    prop = obj[prop_name].GetString();
  }
};

AggregatorOptions::AggregatorOptions() {}

bool AggregatorOptions::leafWithKeepAlive() const {
  return leaf_with_keepalive;
}

unsigned AggregatorOptions::leafConnTimeout() const {
  return leaf_conn_timeout;
}

unsigned AggregatorOptions::leafRecvTimeout() const {
  return leaf_recv_timeout;
}
unsigned AggregatorOptions::leafSendTimeout() const {
  return leaf_send_timeout;
}

unsigned AggregatorOptions::httpPort() const {
  return http_port;
}

void AggregatorOptions::deserialize(const rapidjson::Value& agg) {
  storeProperty(agg, "leaf-with-keepalive", leaf_with_keepalive);
  storeProperty(agg, "leaf-conn-timeout", leaf_conn_timeout);
  storeProperty(agg, "leaf-recv-timeout", leaf_recv_timeout);
  storeProperty(agg, "leaf-send-timeout", leaf_send_timeout);
  storeProperty(agg, "http-port", http_port);
}

StringDictionaryOptions::StringDictionaryOptions() {}

void StringDictionaryOptions::deserialize(const rapidjson::Value& sds) {
  storeProperty(sds, "ssl-cert-file", ssl_cert_file_);
  storeProperty(sds, "ssl-key-file", ssl_key_file_);
  storeProperty(sds, "cache-string-hash", cache_string_hash_);
}

ClusterOptions::ClusterOptions() {}

bool StringDictionaryOptions::cacheStringHash() const {
  return cache_string_hash_;
}

std::string StringDictionaryOptions::sslCertFile() const {
  return ssl_cert_file_;
}

std::string StringDictionaryOptions::sslKeyFile() const {
  return ssl_key_file_;
}

void ClusterOptions::parseClusterConfig(const std::string& file_path,
                                        rapidjson::Document& cluster_json) {
  using namespace rapidjson;

  if (!boost::filesystem::exists(file_path)) {
    throw std::runtime_error("Cluster file " + file_path + " does not exist");
  }

  ReadOnlyFileStream file_stream(file_path);
  char read_buffer[65536];
  rapidjson::FileReadStream json_stream(
      file_stream.getStream(), read_buffer, sizeof(read_buffer));

  cluster_json.ParseStream(json_stream);

  rapidjson::Document sd;

  // Read the raw string literal from a json file
  // THis is so far the best way of editing this kind of strings
  // This file is the master copy of the schema
  // The one in OmniSciWebServer.go is just a copy of this file
  const std::string cluster_conf_schema =
#include "ClusterSchema.json"
      ;

  if (cluster_conf_schema.empty()) {
    throw std::runtime_error("Cluster json schema is empty");
  }
  if (sd.Parse(cluster_conf_schema.c_str()).HasParseError()) {
    throw std::runtime_error("Failed to parse cluster json schema");
  }

  rapidjson::SchemaDocument schema(sd);
  rapidjson::SchemaValidator validator(schema);
  if (!cluster_json.Accept(validator)) {
    std::string err;
    // TODO Print error line number somehow. Rapidjson does not quite have it
    rapidjson::StringBuffer sb;
    validator.GetInvalidSchemaPointer().StringifyUriFragment(sb);
    err += "Invalid schema: ";
    err += sb.GetString();
    err += ", Invalid keyword: ";
    err += validator.GetInvalidSchemaKeyword();
    sb.Clear();
    validator.GetInvalidDocumentPointer().StringifyUriFragment(sb);
    err += ", Invalid document: ";
    err += sb.GetString();
    throw std::runtime_error("Configuration error " + file_path + ", " + err);
  }
}

void ClusterOptions::deserialize(const rapidjson::Value& obj) {
  storeProperty(obj, "dynamic", dynamic_);
  if (obj.HasMember("aggregator")) {
    const rapidjson::Value& agg = obj["aggregator"];
    aggregator.deserialize(agg);
  }
  if (obj.HasMember("stringDictionary")) {
    const rapidjson::Value& sd = obj["stringDictionary"];
    stringdictionary.deserialize(sd);
  }
}

bool ClusterOptions::dynamic() const {
  return dynamic_;
}

std::vector<LeafHostInfo> ClusterOptions::parseClusterConfig(
    const std::string& file_path,
    rapidjson::Document& cluster_json,
    std::vector<std::string>& host_names) {
  using namespace rapidjson;
  host_names.clear();

  parseClusterConfig(file_path, cluster_json);

  std::vector<LeafHostInfo> nodes;
  auto validate_required_props = [](auto node, const std::string& object_name) -> void {
    auto check_member = [](auto const& node,
                           const std::string& object_name,
                           const std::string& prop) -> void {
      if (!node.HasMember(prop)) {
        throw std::runtime_error(
            "Error parsing cluster topology file: missing required property for " +
            object_name + " : " + prop);
      }
    };

    check_member(node, object_name, "port");
    check_member(node, object_name, "data");
    check_member(node, object_name, "node-id");
  };

  auto append_node =
      [&nodes](auto node, NodeRole role, const ClusterOptions& options) -> void {
    std::string host = node.HasMember("hostname") ? node["hostname"].GetString() : "";
    std::string node_id = node.HasMember("node-id") ? node["node-id"].GetString() : "";

    int port =
        node.HasMember("port") ? node["port"].GetInt() : 0;  // TODO Handle default port
    LeafHostInfo lh(host,
                    port,
                    role,
                    options.aggregator.leafWithKeepAlive(),
                    options.aggregator.leafConnTimeout(),
                    options.aggregator.leafRecvTimeout(),
                    options.aggregator.leafSendTimeout(),
                    "",
                    "",
                    node_id);
    nodes.push_back(lh);
  };

  deserialize(cluster_json);

  if (cluster_json.HasMember("hostnames")) {
    const rapidjson::Value& hosts = cluster_json["hostnames"];
    for (Value::ConstValueIterator hosts_itr = hosts.Begin(); hosts_itr != hosts.End();
         ++hosts_itr) {
      std::string host_name = (*hosts_itr).GetString();
      host_names.push_back(host_name);
    }
  }
  // Keep this order the same with omnisci_webserver.go getEndpoints method
  // so that the hostnames are assigned in the same way when not specified
  // See Cluster::create_initial_urlmap
  if (cluster_json.HasMember("stringDictionary")) {
    const rapidjson::Value& sd = cluster_json["stringDictionary"];
    validate_required_props(sd.GetObject(), "stringDictionary");
    append_node(sd.GetObject(), NodeRole::String, *this);
  }

  if (cluster_json.HasMember("leaves")) {
    const rapidjson::Value& leaves = cluster_json.operator[]("leaves");
    uint itr_leaves_n = 0;
    for (Value::ConstValueIterator itr_leaves = leaves.Begin();
         itr_leaves != leaves.End();
         ++itr_leaves, ++itr_leaves_n) {
      validate_required_props(itr_leaves->GetObject(),
                              "leaf[" + std::to_string(itr_leaves_n) + "]");
      append_node(itr_leaves->GetObject(), NodeRole::DbLeaf, *this);
    }
  }

  if (cluster_json.HasMember("aggregator")) {
    const rapidjson::Value& agg = cluster_json["aggregator"];
    validate_required_props(agg.GetObject(), "aggregator");
    append_node(agg.GetObject(), NodeRole::Aggregator, *this);
  }

  return nodes;
}

void ClusterOptions::validateNode(const std::string& node_id,
                                  const std::vector<LeafHostInfo>& hosts,
                                  const std::vector<std::string>& host_names) {
  if (dynamic()) {
    int host_idx = Distributed::Cluster::getHostinfoIndex(node_id, hosts);
    if (host_idx > 0) {
      auto& host = hosts[host_idx];
      if ("localhost" != host.getHost() && !host.getHost().empty()) {
        auto host_name = boost::asio::ip::host_name();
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

void ClusterOptions::validateConfig(const std::string node_id,
                                    const std::vector<LeafHostInfo>& hosts,
                                    const std::vector<std::string>& host_names) {
  if (hosts.empty()) {
    throw std::runtime_error("Hostnames can't be empty");
  }

  if (Cluster::getHostip(boost::asio::ip::host_name()).empty()) {
    throw std::runtime_error("Host IP did not resolve");
  }

  for (auto host_name : host_names) {
    if (Cluster::getHostip(host_name).empty()) {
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

  if (dynamic()) {
    validateDynamicConfig(hosts, host_names);
  } else {
    validateStaticConfig(hosts, host_names);
  }
  validateNode(node_id, hosts, host_names);
}

void ClusterOptions::validateDynamicConfig(const std::vector<LeafHostInfo>& hosts,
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
    if (!host_name.empty()) {
      auto itr = std::find(std::begin(host_names), std::end(host_names), host_name);
      if (itr == std::end(host_names)) {
        throw std::runtime_error("Host " + host_name +
                                 " not found in the hostnames list");
      }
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

void ClusterOptions::validateStaticConfig(const std::vector<LeafHostInfo>& hosts,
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
};  // namespace Distributed

#endif
