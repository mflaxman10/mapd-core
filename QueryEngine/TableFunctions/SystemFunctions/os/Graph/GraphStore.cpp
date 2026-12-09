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

#include "QueryEngine/TableFunctions/SystemFunctions/os/Graph/GraphStore.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

#include <boost/filesystem.hpp>

#include "Catalog/SysCatalog.h"
#include "Shared/SysDefinitions.h"

namespace heavydb_graph {
namespace {

constexpr char kArtifactMagic[] = "HGRAPH01";
constexpr uint32_t kArtifactVersion = 1;
constexpr size_t kMagicLen = 8;

std::pair<int32_t, std::string> store_key(const int32_t db_id, const std::string& graph_name) {
  return {db_id, graph_name};
}

template <typename T>
void write_pod(std::ostream& out, const T& value) {
  out.write(reinterpret_cast<const char*>(&value), sizeof(T));
  if (!out) {
    throw std::runtime_error("Failed while writing graph artifact.");
  }
}

template <typename T>
T read_pod(std::istream& in) {
  T value{};
  in.read(reinterpret_cast<char*>(&value), sizeof(T));
  if (!in) {
    throw std::runtime_error("Failed while reading graph artifact.");
  }
  return value;
}

template <typename T>
void write_vector(std::ostream& out, const std::vector<T>& values) {
  if (!values.empty()) {
    out.write(reinterpret_cast<const char*>(values.data()),
              static_cast<std::streamsize>(sizeof(T) * values.size()));
    if (!out) {
      throw std::runtime_error("Failed while writing graph artifact vector.");
    }
  }
}

template <typename T>
std::vector<T> read_vector(std::istream& in, const size_t size) {
  std::vector<T> values(size);
  if (size != 0) {
    in.read(reinterpret_cast<char*>(values.data()),
            static_cast<std::streamsize>(sizeof(T) * size));
    if (!in) {
      throw std::runtime_error("Failed while reading graph artifact vector.");
    }
  }
  return values;
}

void write_string(std::ostream& out, const std::string& value) {
  const uint64_t size = value.size();
  write_pod(out, size);
  out.write(value.data(), static_cast<std::streamsize>(size));
  if (!out) {
    throw std::runtime_error("Failed while writing graph artifact string.");
  }
}

std::string read_string(std::istream& in) {
  const uint64_t size = read_pod<uint64_t>(in);
  if (size > uint64_t(64) * 1024 * 1024) {
    throw std::runtime_error("Corrupt graph artifact string length.");
  }
  std::string value(size, '\0');
  in.read(value.data(), static_cast<std::streamsize>(size));
  if (!in) {
    throw std::runtime_error("Failed while reading graph artifact string.");
  }
  return value;
}

void write_artifact(const std::string& path,
                    const int32_t db_id,
                    const std::string& db_name,
                    const std::string& graph_name,
                    const std::vector<int64_t>& node_keys,
                    const std::vector<int32_t>& edge_sources,
                    const std::vector<int32_t>& edge_targets,
                    const std::vector<double>& edge_weights) {
  boost::filesystem::create_directories(boost::filesystem::path(path).parent_path());
  const std::string tmp_path = path + ".tmp";
  std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
  if (!out) {
    throw std::runtime_error("Unable to open graph artifact for write: " + tmp_path);
  }
  out.write(kArtifactMagic, kMagicLen);
  write_pod(out, kArtifactVersion);
  write_pod(out, db_id);
  write_string(out, db_name);
  write_string(out, graph_name);
  const uint64_t num_nodes = node_keys.size();
  const uint64_t num_edges = edge_sources.size();
  write_pod(out, num_nodes);
  write_pod(out, num_edges);
  write_vector(out, node_keys);
  write_vector(out, edge_sources);
  write_vector(out, edge_targets);
  write_vector(out, edge_weights);
  out.close();
  if (!out) {
    throw std::runtime_error("Failed to complete graph artifact write: " + tmp_path);
  }
  boost::filesystem::rename(tmp_path, path);
}

struct ArtifactData {
  int32_t db_id{0};
  std::string db_name;
  std::string graph_name;
  std::vector<int64_t> node_keys;
  std::vector<int32_t> edge_sources;
  std::vector<int32_t> edge_targets;
  std::vector<double> edge_weights;
};

ArtifactData read_artifact(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("Unable to open graph artifact: " + path);
  }
  char magic[kMagicLen] = {};
  in.read(magic, kMagicLen);
  if (!in || std::memcmp(magic, kArtifactMagic, kMagicLen) != 0) {
    throw std::runtime_error("Invalid graph artifact magic: " + path);
  }
  const auto version = read_pod<uint32_t>(in);
  if (version != kArtifactVersion) {
    throw std::runtime_error("Unsupported graph artifact version in " + path);
  }
  ArtifactData data;
  data.db_id = read_pod<int32_t>(in);
  data.db_name = read_string(in);
  data.graph_name = read_string(in);
  const auto num_nodes = read_pod<uint64_t>(in);
  const auto num_edges = read_pod<uint64_t>(in);
  if (num_nodes > uint64_t(std::numeric_limits<int32_t>::max()) ||
      num_edges > uint64_t(std::numeric_limits<int32_t>::max())) {
    throw std::runtime_error("Graph artifact exceeds int32 indexing limits: " + path);
  }
  data.node_keys = read_vector<int64_t>(in, static_cast<size_t>(num_nodes));
  data.edge_sources = read_vector<int32_t>(in, static_cast<size_t>(num_edges));
  data.edge_targets = read_vector<int32_t>(in, static_cast<size_t>(num_edges));
  data.edge_weights = read_vector<double>(in, static_cast<size_t>(num_edges));
  return data;
}

std::vector<std::pair<int32_t, int32_t>> make_edge_pairs(
    const std::vector<int32_t>& sources,
    const std::vector<int32_t>& targets) {
  std::vector<std::pair<int32_t, int32_t>> edges(sources.size());
  for (size_t i = 0; i < sources.size(); ++i) {
    edges[i] = {sources[i], targets[i]};
  }
  return edges;
}

}  // namespace

PersistentGraph::PersistentGraph(const int32_t db_id_in,
                                 std::string db_name_in,
                                 std::string graph_name_in,
                                 std::vector<int64_t> node_keys_in,
                                 const std::vector<int32_t>& edge_sources,
                                 const std::vector<int32_t>& edge_targets,
                                 const std::vector<double>& edge_weights)
    : db_id(db_id_in)
    , db_name(std::move(db_name_in))
    , graph_name(std::move(graph_name_in))
    , node_keys(std::move(node_keys_in))
    , num_edges(static_cast<int64_t>(edge_sources.size())) {
  const auto edge_pairs = make_edge_pairs(edge_sources, edge_targets);
  graph = GraphT(edge_pairs.data(),
                 edge_pairs.data() + edge_pairs.size(),
                 edge_weights.data(),
                 node_keys.size());
  node_key_to_idx.reserve(node_keys.size());
  for (size_t i = 0; i < node_keys.size(); ++i) {
    node_key_to_idx[node_keys[i]] = static_cast<int32_t>(i);
  }
}

GraphStore& GraphStore::instance() {
  static GraphStore store;
  return store;
}

std::string GraphStore::artifactRoot() {
  return g_base_path + "/" + shared::kDataDirectoryName + "/graph_artifacts";
}

std::string GraphStore::sanitizeName(const std::string& name) {
  std::string out;
  out.reserve(name.size());
  for (const unsigned char c : name) {
    out.push_back(std::isalnum(c) || c == '_' || c == '-' ? static_cast<char>(c) : '_');
  }
  if (out.empty()) {
    out = "graph";
  }
  return out;
}

std::string GraphStore::artifactPath(const int32_t db_id, const std::string& graph_name) {
  uint64_t hash = 1469598103934665603ULL;
  for (const unsigned char c : graph_name) {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  std::ostringstream oss;
  oss << artifactRoot() << "/db_" << db_id << "/" << sanitizeName(graph_name) << "_"
      << std::hex << hash << ".hgraph";
  return oss.str();
}

std::shared_ptr<const PersistentGraph> GraphStore::createGraph(
    const int32_t db_id,
    const std::string& db_name,
    const std::string& graph_name,
    const std::vector<int64_t>& source_keys,
    const std::vector<int64_t>& target_keys,
    const std::vector<double>& weights) {
  if (source_keys.size() != target_keys.size() || source_keys.size() != weights.size()) {
    throw std::runtime_error("Graph edge columns have inconsistent lengths.");
  }
  if (source_keys.empty()) {
    throw std::runtime_error("Cannot create a graph with zero edges.");
  }

  robin_hood::unordered_flat_map<int64_t, int32_t> key_to_idx;
  key_to_idx.reserve(source_keys.size() * 2);
  std::vector<int64_t> node_keys;
  node_keys.reserve(source_keys.size());
  std::vector<int32_t> edge_sources(source_keys.size());
  std::vector<int32_t> edge_targets(source_keys.size());

  auto intern_key = [&key_to_idx, &node_keys](const int64_t key) {
    const auto [it, inserted] =
        key_to_idx.emplace(key, static_cast<int32_t>(node_keys.size()));
    if (inserted) {
      node_keys.push_back(key);
      if (node_keys.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
        throw std::runtime_error("Graph node count exceeds int32 vertex index range.");
      }
    }
    return it->second;
  };

  for (size_t edge_idx = 0; edge_idx < source_keys.size(); ++edge_idx) {
    edge_sources[edge_idx] = intern_key(source_keys[edge_idx]);
    edge_targets[edge_idx] = intern_key(target_keys[edge_idx]);
    if (!(weights[edge_idx] >= 0.0)) {
      throw std::runtime_error("Graph edge weights must be non-negative and non-null.");
    }
  }

  auto graph = std::make_shared<PersistentGraph>(db_id,
                                                 db_name,
                                                 graph_name,
                                                 std::move(node_keys),
                                                 edge_sources,
                                                 edge_targets,
                                                 weights);
  const auto path = artifactPath(db_id, graph_name);
  write_artifact(path,
                 db_id,
                 db_name,
                 graph_name,
                 graph->node_keys,
                 edge_sources,
                 edge_targets,
                 weights);
  graph->artifact_bytes = static_cast<int64_t>(boost::filesystem::file_size(path));

  std::lock_guard<std::mutex> lock(mutex_);
  const auto key = store_key(db_id, graph_name);
  if (graphs_.find(key) != graphs_.end()) {
    throw std::runtime_error("Graph " + graph_name + " is already materialized.");
  }
  graphs_[key] = graph;
  return graph;
}

std::shared_ptr<const PersistentGraph> GraphStore::loadArtifactFile(
    const std::string& path) {
  auto data = read_artifact(path);
  auto graph = std::make_shared<PersistentGraph>(data.db_id,
                                                 data.db_name,
                                                 data.graph_name,
                                                 std::move(data.node_keys),
                                                 data.edge_sources,
                                                 data.edge_targets,
                                                 data.edge_weights);
  graph->artifact_bytes = static_cast<int64_t>(boost::filesystem::file_size(path));
  graphs_[store_key(graph->db_id, graph->graph_name)] = graph;
  return graph;
}

void GraphStore::loadArtifactsLocked() {
  if (artifact_scan_complete_) {
    return;
  }
  const auto root = artifactRoot();
  if (!boost::filesystem::exists(root)) {
    artifact_scan_complete_ = true;
    return;
  }
  for (boost::filesystem::recursive_directory_iterator it(root), end; it != end; ++it) {
    if (!boost::filesystem::is_regular_file(it->path()) ||
        it->path().extension() != ".hgraph") {
      continue;
    }
    try {
      auto data = read_artifact(it->path().string());
      const auto key = store_key(data.db_id, data.graph_name);
      if (graphs_.find(key) == graphs_.end()) {
        auto graph = std::make_shared<PersistentGraph>(data.db_id,
                                                       data.db_name,
                                                       data.graph_name,
                                                       std::move(data.node_keys),
                                                       data.edge_sources,
                                                       data.edge_targets,
                                                       data.edge_weights);
        graph->artifact_bytes =
            static_cast<int64_t>(boost::filesystem::file_size(it->path()));
        graphs_[key] = graph;
      }
    } catch (const std::exception& e) {
      throw std::runtime_error("Failed loading graph artifact " + it->path().string() +
                               ": " + e.what());
    }
  }
  artifact_scan_complete_ = true;
}

std::shared_ptr<const PersistentGraph> GraphStore::getGraph(const std::string& graph_ref) {
  std::lock_guard<std::mutex> lock(mutex_);
  loadArtifactsLocked();

  std::string db_filter;
  std::string graph_name = graph_ref;
  const auto dot_pos = graph_ref.find('.');
  if (dot_pos != std::string::npos) {
    db_filter = graph_ref.substr(0, dot_pos);
    graph_name = graph_ref.substr(dot_pos + 1);
  }

  std::shared_ptr<const PersistentGraph> match;
  size_t num_matches = 0;
  for (const auto& [key, graph] : graphs_) {
    if (graph->graph_name != graph_name) {
      continue;
    }
    if (!db_filter.empty() && graph->db_name != db_filter) {
      continue;
    }
    match = graph;
    ++num_matches;
  }
  if (num_matches == 1) {
    return match;
  }
  if (num_matches > 1) {
    throw std::runtime_error("Graph reference " + graph_ref +
                             " is ambiguous; qualify it as <database>.<graph>.");
  }
  throw std::runtime_error("Graph " + graph_ref + " does not exist or is not materialized.");
}

bool GraphStore::dropGraph(const int32_t db_id, const std::string& graph_name) {
  const auto path = artifactPath(db_id, graph_name);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    graphs_.erase(store_key(db_id, graph_name));
  }
  boost::system::error_code ec;
  const bool existed = boost::filesystem::exists(path, ec);
  if (existed) {
    boost::filesystem::remove(path, ec);
    if (ec) {
      throw std::runtime_error("Failed removing graph artifact " + path + ": " +
                               ec.message());
    }
  }
  return existed;
}

}  // namespace heavydb_graph
