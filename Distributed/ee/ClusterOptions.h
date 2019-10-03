/*
 * Copyright 2019 OmniSci Technologies, Inc.
 *
 */

/*
 * @file    Cluster.cpp
 * Copyright (c) 2019 OmniSci Technologies, Inc.  All rights reserved.
 */

#ifndef CLUSTEROPTIONS_H
#define CLUSTEROPTIONS_H

#if defined(HAVE_DISTRIBUTED_5_0)

#include "LeafHostInfo.h"
#include "rapidjson/schema.h"

namespace Distributed {

class RapidJsonDeserializer {
 public:
  static void storeProperty(const rapidjson::Value& obj,
                            const std::string& prop_name,
                            unsigned& prop);
  static void storeProperty(const rapidjson::Value& obj,
                            const std::string& prop_name,
                            bool& prop);

 protected:
  virtual void deserialize(const rapidjson::Value& obj) = 0;
};

class AggregatorOptions : protected RapidJsonDeserializer {
 public:
  unsigned leafConnTimeout() const;
  unsigned leafRecvTimeout() const;
  unsigned leafSendTimeout() const;
  unsigned httpPort() const;
  static constexpr unsigned default_http_port = 6278;

 protected:
  void deserialize(const rapidjson::Value& obj) override;

 private:
  explicit AggregatorOptions();

  unsigned leaf_conn_timeout = LeafHostInfo::default_connect_timeout;
  unsigned leaf_recv_timeout = LeafHostInfo::default_recv_timeout;
  unsigned leaf_send_timeout = LeafHostInfo::default_send_timeout;
  unsigned http_port = default_http_port;

  friend class Cluster;
  friend class ClusterOptions;
};

class StringDictionaryOptions {
 public:
  bool cacheStringHash() const;

  static constexpr bool default_cache_sring_hash = false;

 private:
  explicit StringDictionaryOptions();
  bool cache_sring_hash_ = default_cache_sring_hash;
  friend class Cluster;
  friend class ClusterOptions;
};

class ClusterOptions : protected RapidJsonDeserializer {
 public:
  explicit ClusterOptions();
  AggregatorOptions aggregator;
  StringDictionaryOptions stringdictionary;
  bool dynamic() const;
  std::vector<LeafHostInfo> parseClusterConfig(const std::string& file_path,
                                               rapidjson::Document& json,
                                               std::vector<std::string>& host_names);

  void validateConfig(const std::vector<LeafHostInfo>& hosts,
                      const std::vector<std::string>& host_names);

  static constexpr bool default_dynamic = false;

 protected:
  void deserialize(const rapidjson::Value& obj) override;

  void validateDynamicConfig(const std::vector<LeafHostInfo>& hosts,
                             const std::vector<std::string>& host_names);

  void validateStaticConfig(const std::vector<LeafHostInfo>& hosts,
                            const std::vector<std::string>& host_names);
  void validateNode(const std::string& node_id,
                    const std::vector<LeafHostInfo>& hosts,
                    const std::vector<std::string>& host_names);

 private:
  bool dynamic_ = default_dynamic;
  static void parseClusterConfig(const std::string& file_path, rapidjson::Document& json);
};

};  // namespace Distributed

#endif
#endif
