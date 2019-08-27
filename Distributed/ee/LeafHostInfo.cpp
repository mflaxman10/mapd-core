#include "LeafHostInfo.h"
#include <rapidjson/filereadstream.h>
#include <boost/filesystem.hpp>
#include <cstdio>
#include "QueryEngine/JsonAccessors.h"

#if defined(HAVE_DISTRIBUTED_5_0)

#include <algorithm>
#include <fstream>
#include "Cluster.h"
#include "iostream"
#include "rapidjson/schema.h"
#include "rapidjson/stringbuffer.h"

#endif

namespace {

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

NodeRole parse_role(const std::string& str) {
  if (str == "dbleaf") {
    return NodeRole::DbLeaf;
  }
  CHECK_EQ(std::string("string"), str);
  return NodeRole::String;
}

}  // namespace

std::vector<LeafHostInfo> LeafHostInfo::parseClusterConfig(const std::string& file_path,
                                                           const unsigned connect_timeout,
                                                           const unsigned recv_timeout,
                                                           const unsigned send_timeout,
                                                           const std::string& ca_cert) {
  ReadOnlyFileStream file_stream(file_path);
  char read_buffer[65536];
  rapidjson::FileReadStream json_stream(
      file_stream.getStream(), read_buffer, sizeof(read_buffer));
  rapidjson::Document cluster_json;
  cluster_json.ParseStream(json_stream);

  CHECK(cluster_json.IsArray());
  std::vector<LeafHostInfo> leaves;
  for (auto leaf_it = cluster_json.Begin(); leaf_it != cluster_json.End(); ++leaf_it) {
    const auto& leaf = *leaf_it;
    CHECK(leaf.IsObject());
    const auto host = json_str(field(leaf, "host"));
    const auto port = static_cast<uint16_t>(json_i64(field(leaf, "port")));
    const auto role = parse_role(json_str(field(leaf, "role")));
    leaves.emplace_back(
        host, port, role, connect_timeout, recv_timeout, send_timeout, ca_cert);
  }
  return leaves;
}

#if defined(HAVE_DISTRIBUTED_5_0)

// Keep this in synch with the duplicate in
// OmniSciWebServer.go
const std::string cluster_conf_schema =
    "{"
    "    \"$id\": \"https://example.com/arrays.schema.json\","
    "    \"$schema\": \"http://json-schema.org/draft-07/schema#\","
    "    \"description\": \"The json schema for the new cluster file\","
    "    \"type\": \"object\","
    "    \"additionalProperties\": false,"
    "    \"properties\": {"
    "        \"hostnames\": {"
    "            \"type\": \"array\","
    "            \"items\": {"
    "                \"type\": \"string\""
    "            }"
    "        },"
    "        \"dynamic\": {"
    "            \"type\": \"boolean\""
    "        },"
    "        \"aggregator\": {"
    "            \"type\": \"object\","
    "            \"$ref\": \"#/definitions/aggregator\""
    "        },"
    "        \"stringDictionary\": {"
    "            \"type\": \"object\","
    "            \"$ref\": \"#/definitions/stringDictionary\""
    "        },"
    "        \"leaves\": {"
    "            \"type\": \"array\","
    "            \"items\": {"
    "                \"$ref\": \"#/definitions/leaf\""
    "            },"
    "            \"description\": \"The leaves on this host\""
    "        }"
    "    },"
    "    \"definitions\": {"
    "        \"stringDictionary\": {"
    "            \"type\": \"object\","
    "            \"required\": ["
    "                \"data\","
    "                \"port\""
    "            ],"
    "            \"additionalProperties\": false,"
    "            \"properties\": {"
    "                \"nodeId\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The nodeId on the cluster\""
    "                },"
    "                \"data\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"Base path for storage\""
    "                },"
    "                \"port\": {"
    "                    \"type\": \"integer\","
    "                    \"description\": \"Port number to bind to\""
    "                },"
    "                \"hostname\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The host name where this node will run\""
    "                },"
    "                \"ssl_cert_file\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The ssl certificate file location\""
    "                },"
    "                \"ssl_key_file\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The ssl key file location\""
    "                },"
    "                \"cache-string-hash\": {"
    "                    \"type\": \"boolean\","
    "                    \"description\": \"Enable chache to store hashes in string "
    "dictionary server\""
    "                }"
    "            }"
    "        },"
    "        \"leaf\": {"
    "            \"type\": \"object\","
    "            \"required\": ["
    "                \"data\","
    "                \"port\""
    "            ],"
    "            \"additionalProperties\": false,"
    "            \"properties\": {"
    "                \"nodeId\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The nodeId on the cluster\""
    "                },"
    "                \"data\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"Base path for storage\""
    "                },"
    "                \"port\": {"
    "                    \"type\": \"integer\","
    "                    \"description\": \"Port number to bind to\""
    "                },"
    "                \"hostname\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The host name where this node will run\""
    "                }"
    "            }"
    "        },"
    "        \"aggregator\": {"
    "            \"type\": \"object\","
    "            \"required\": ["
    "                \"data\","
    "                \"port\""
    "            ],"
    "            \"additionalProperties\": false,"
    "            \"properties\": {"
    "                \"nodeId\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The nodeId on the cluster\""
    "                },"
    "                \"port\": {"
    "                    \"type\": \"integer\","
    "                    \"description\": \"Port number to bind to\""
    "                },"
    "                \"data\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"Base path for storage\""
    "                },"
    "                \"hostname\": {"
    "                    \"type\": \"string\","
    "                    \"description\": \"The host name where this node will run\""
    "                },"
    "                \"leaf_conn_timeout\": {"
    "                    \"type\": \"integer\","
    "                    \"description\": \"Leaf connect timeout, in milliseconds.\""
    "                },"
    "                \"leaf_recv_timeout\": {"
    "                    \"type\": \"integer\","
    "                    \"description\": \"Leaf receive timeout, in milliseconds.\""
    "                },"
    "                \"leaf_send_timeout\": {"
    "                    \"type\": \"integer\","
    "                    \"description\": \"Leaf send timeout, in milliseconds.\""
    "                }"
    "            }"
    "        }"
    "    }"
    "}"
    "";

void LeafHostInfo::parseClusterConfig(const std::string& file_path,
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

// Parse new clustoer file that combines string dictionary , aggregators and leaves
std::vector<LeafHostInfo> LeafHostInfo::parseClusterConfig(
    const std::string& file_path,
    rapidjson::Document& cluster_json,
    bool& dynamic,
    std::vector<std::string>& host_names) {
  using namespace rapidjson;
  host_names.clear();

  parseClusterConfig(file_path, cluster_json);

  std::vector<LeafHostInfo> nodes;
  auto append_node = [&nodes](auto node, NodeRole role) -> void {
    std::string host = node.HasMember("hostname") ? node["hostname"].GetString() : "";
    std::string node_id = node.HasMember("nodeId") ? node["nodeId"].GetString() : "";

    int port =
        node.HasMember("port") ? node["port"].GetInt() : 0;  // TODO Handle default port
    LeafHostInfo lh(host,
                    port,
                    role,
                    LeafHostInfo::default_connect_timeout,
                    LeafHostInfo::default_recv_timeout,
                    LeafHostInfo::default_send_timeout,
                    "",
                    node_id);
    nodes.push_back(lh);
  };

  if (cluster_json.HasMember("dynamic")) {
    dynamic = cluster_json["dynamic"].GetBool();
  } else {
    dynamic = Distributed::ClusterOptions::default_dynamic;
  }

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
    append_node(sd.GetObject(), NodeRole::String);
  }

  if (cluster_json.HasMember("leaves")) {
    const rapidjson::Value& leaves = cluster_json.operator[]("leaves");
    for (Value::ConstValueIterator itr_leaves = leaves.Begin();
         itr_leaves != leaves.End();
         ++itr_leaves) {
      append_node(itr_leaves->GetObject(), NodeRole::DbLeaf);
    }
  }

  if (cluster_json.HasMember("aggregator")) {
    const rapidjson::Value& agg = cluster_json["aggregator"];
    append_node(agg.GetObject(), NodeRole::Aggregator);
  }

  return nodes;
}
#endif  // HAVE_DISTRIBUTED_5_0
