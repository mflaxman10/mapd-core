/*
 * Copyright 2022 HEAVY.AI, Inc.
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

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <map>
#include <unordered_map>
#include <vector>

#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/graph_traits.hpp>

#include "ThirdParty/robin_hood/robin_hood.h"

namespace heavydb_graph {

struct PersistentGraph {
  using GraphT = boost::adjacency_list<boost::listS,
                                       boost::vecS,
                                       boost::directedS,
                                       boost::no_property,
                                       boost::property<boost::edge_weight_t, double>>;

  int32_t db_id{0};
  std::string db_name;
  std::string graph_name;
  std::vector<int64_t> node_keys;
  robin_hood::unordered_flat_map<int64_t, int32_t> node_key_to_idx;
  int64_t num_edges{0};
  int64_t artifact_bytes{0};
  GraphT graph;

  PersistentGraph(const int32_t db_id_in,
                  std::string db_name_in,
                  std::string graph_name_in,
                  std::vector<int64_t> node_keys_in,
                  const std::vector<int32_t>& edge_sources,
                  const std::vector<int32_t>& edge_targets,
                  const std::vector<double>& edge_weights);

  int32_t getNodeIndex(const int64_t key) const {
    const auto it = node_key_to_idx.find(key);
    return it == node_key_to_idx.end() ? -1 : it->second;
  }

  int64_t getNodeKey(const int32_t idx) const { return node_keys.at(idx); }
  int64_t numVertices() const { return static_cast<int64_t>(node_keys.size()); }
  int64_t numEdges() const { return num_edges; }
};

class GraphStore {
 public:
  static GraphStore& instance();

  std::shared_ptr<const PersistentGraph> createGraph(
      int32_t db_id,
      const std::string& db_name,
      const std::string& graph_name,
      const std::vector<int64_t>& source_keys,
      const std::vector<int64_t>& target_keys,
      const std::vector<double>& weights);

  std::shared_ptr<const PersistentGraph> getGraph(const std::string& graph_ref);

  bool dropGraph(int32_t db_id, const std::string& graph_name);

  static std::string artifactPath(int32_t db_id, const std::string& graph_name);
  static std::string artifactRoot();

 private:
  using StoreKey = std::pair<int32_t, std::string>;

  std::shared_ptr<const PersistentGraph> loadArtifactFile(const std::string& path);
  void loadArtifactsLocked();
  static std::string sanitizeName(const std::string& name);

  std::mutex mutex_;
  std::map<StoreKey, std::shared_ptr<const PersistentGraph>> graphs_;
  bool artifact_scan_complete_{false};
};

}  // namespace heavydb_graph
