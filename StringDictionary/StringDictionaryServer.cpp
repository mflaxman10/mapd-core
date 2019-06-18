#include "Shared/File.h"

#include "Shared/SysInfo.h"
#include "Shared/mapd_shared_ptr.h"
#include "StringDictionary.h"
#include "gen-cpp/RemoteStringDictionary.h"

#include <glog/logging.h>
#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/server/TThreadedServer.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TServerSocket.h>
#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/filesystem.hpp>
#include <boost/make_unique.hpp>
#include <boost/program_options.hpp>
#include <boost/range/iterator_range.hpp>
#include <regex>

#include "MapDRelease.h"
#include "Shared/file_delete.h"
#include "Shared/measure.h"

#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>

bool g_sds_cache_string_hash{false};
namespace {

void throw_sds_exception(const std::string& errstr) {
  TSDSException ex;
  ex.error_msg = errstr;
  LOG(ERROR) << ex.error_msg;
  throw ex;
}

class RemoteStringDictionary : virtual public RemoteStringDictionaryIf {
 public:
  RemoteStringDictionary(const std::string& base_path) : base_path_(base_path) {
    LOG(INFO) << "Remote String Dictionary Started, base_path : " << base_path_;
    start_time_ = std::time(nullptr);
  }

  void create(const TDictRef& dict_ref, const bool is_temp) override {
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    auto dict_path = base_path_ / ("DB_" + std::to_string(ref.dbId) + "_DICT_" +
                                   std::to_string(ref.dictId));
    if (!is_temp) {
      boost::filesystem::create_directory(dict_path);
    }
    createDictionaryFromPath(ref, dict_path, is_temp);
  }

  void drop(const TDictRef& dict_ref) override {
    mapd_lock_guard<mapd_shared_mutex> write_lock(string_dictionaries_mutex_);
    auto dict_path = base_path_ / ("DB_" + std::to_string(dict_ref.dbId) + "_DICT_" +
                                   std::to_string(dict_ref.dictId));
    DictRef ref(dict_ref.dbId, dict_ref.dictId);
    const auto deleted = string_dictionaries_.erase(ref);
    if (size_t(1) != deleted) {
      LOG(ERROR) << "Tried to Drop Dictionary " << dict_path
                 << " but it does not exist, please run VALIDATE on your cluster";
    }

    File_Namespace::renameForDelete(dict_path.string());
  }

  int32_t get(const std::string& str, const TDictRef& dict_ref) override {
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    return getStringDictionary(ref)->getIdOfString(str);
  }

  void get_string(std::string& _return,
                  const int32_t string_id,
                  const TDictRef& dict_ref) override {
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    _return = getStringDictionary(ref)->getString(string_id);
  }

  int64_t storage_entry_count(const TDictRef& dict_ref) override {
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    return getStringDictionary(ref)->storageEntryCount();
  }

  void get_like(std::vector<int32_t>& _return,
                const std::string& pattern,
                const bool icase,
                const bool is_simple,
                const std::string& escape,
                const int64_t generation,
                const TDictRef& dict_ref) override {
    if (size_t(1) != escape.size()) {
      throw_sds_exception("Expected a 1-character escape");
    }
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    _return = getStringDictionary(ref)->getLike(
        pattern, icase, is_simple, escape.front(), generation);
  }

  void get_compare(std::vector<int32_t>& _return,
                   const std::string& pattern,
                   const std::string& comp_operator,
                   const int64_t generation,
                   const TDictRef& dict_ref) override {
    if (comp_operator.size() > size_t(2)) {
      throw_sds_exception("Expected a comparison operator of up to 2 characters");
    }
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    _return = getStringDictionary(ref)->getCompare(pattern, comp_operator, generation);
  }

  void get_regexp_like(std::vector<int32_t>& _return,
                       const std::string& pattern,
                       const std::string& escape,
                       const int64_t generation,
                       const TDictRef& dict_ref) override {
    if (size_t(1) != escape.size()) {
      throw_sds_exception("Expected a 1-character escape");
    }
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    _return =
        getStringDictionary(ref)->getRegexpLike(pattern, escape.front(), generation);
  }

  void get_or_add_bulk_array(std::vector<std::vector<int32_t>>& ids_array,
                             const std::vector<std::vector<std::string>>& strings_array,
                             const TDictRef& dict_ref) override {
    if (strings_array.empty()) {
      return;
    }
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    getStringDictionary(ref)->getOrAddBulkArray(strings_array, ids_array);
  }

  void get_or_add_bulk(std::vector<int32_t>& _return,
                       const std::vector<std::string>& strings,
                       const TDictRef& dict_ref) override {
    if (strings.empty()) {
      return;
    }
    _return.resize(strings.size());
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    getStringDictionary(ref)->getOrAddBulk(strings, &_return[0]);
  }

  void populate_string_ids(std::vector<int32_t>& dest_ids,
                           const TDictRef& dest_dict_ref,
                           const std::vector<int32_t>& source_ids,
                           const TDictRef& source_dict_ref) override {
    const DictRef d_ref(dest_dict_ref.dbId, dest_dict_ref.dictId);
    const DictRef s_ref(source_dict_ref.dbId, source_dict_ref.dictId);

    auto source_dict = getStringDictionary(s_ref);
    auto dest_dict = getStringDictionary(d_ref);

    StringDictionary::populate_string_ids(dest_ids, dest_dict, source_ids, source_dict);
  }

  void populate_string_array_ids(
      std::vector<std::vector<int32_t>>& dest_array_ids,
      const TDictRef& dest_dict_ref,
      const std::vector<std::vector<int32_t>>& source_array_ids,
      const TDictRef& source_dict_ref) override {
    const DictRef d_ref(dest_dict_ref.dbId, dest_dict_ref.dictId);
    const DictRef s_ref(source_dict_ref.dbId, source_dict_ref.dictId);

    auto source_dict = getStringDictionary(s_ref);
    auto dest_dict = getStringDictionary(d_ref);

    StringDictionary::populate_string_array_ids(
        dest_array_ids, dest_dict, source_array_ids, source_dict);
  }

  void translate_string_ids(std::vector<int32_t>& dest_ids,
                            const TDictRef& dest_dict_ref,
                            const std::vector<int32_t>& source_ids,
                            const TDictRef& source_dict_ref,
                            const int32_t dest_generation) override {
    const DictRef d_ref(dest_dict_ref.dbId, dest_dict_ref.dictId);
    const DictRef s_ref(source_dict_ref.dbId, source_dict_ref.dictId);

    auto dest_dict = getStringDictionary(d_ref);
    auto source_dict = getStringDictionary(s_ref);
    dest_ids.reserve(source_ids.size());
    for (const int32_t source_id : source_ids) {
      if (source_id < 0) {
        throw_sds_exception("Unexpected negative source ID");
      }
      dest_ids.push_back(truncate_to_generation(
          dest_dict->getIdOfString(source_dict->getString(source_id)), dest_generation));
    }
  }

  bool checkpoint(const TDictRef& dict_ref) override {
    DictRef ref(dict_ref.dbId, dict_ref.dictId);
    return getStringDictionary(ref)->checkpoint();
  }

  void get_status(TDictStatus& return_) override {
    return_.start_time = start_time_;
    return_.host_name = get_hostname();
    return_.version = MAPD_RELEASE;
  }

 private:
  StringDictionary* getStringDictionary(const DictRef& dict_ref) {
    {
      mapd_shared_lock<mapd_shared_mutex> read_lock(string_dictionaries_mutex_);
      const auto it = string_dictionaries_.find(dict_ref);
      if (it != string_dictionaries_.end()) {
        return it->second.get();
      }
    }
    // we are here because the dictionary is not currently
    // iniitalized off disk
    auto dict_path = base_path_ / ("DB_" + std::to_string(dict_ref.dbId) + "_DICT_" +
                                   std::to_string(dict_ref.dictId));
    // const bool is_temp = false;
    return createDictionaryFromPath(dict_ref, dict_path, false);
  }

  StringDictionary* createDictionaryFromPath(const DictRef dict_ref,
                                             const boost::filesystem::path& dict_path,
                                             const bool is_temp) {
    mapd_lock_guard<mapd_shared_mutex> write_lock(string_dictionaries_mutex_);
    const auto it = string_dictionaries_.find(dict_ref);
    if (it != string_dictionaries_.end()) {
      return it->second.get();
    }

    const DictRef ref(dict_ref.dbId, dict_ref.dictId);

    auto clock_begin = timer_start();
    const auto it_ok = string_dictionaries_.emplace(
        ref,
        boost::make_unique<StringDictionary>(
            dict_path.string(), is_temp, true, g_sds_cache_string_hash));
    if (!it_ok.second) {
      throw_sds_exception("Duplicate dict_ref " + std::to_string(ref.dbId) + "+" +
                          std::to_string(ref.dictId));
    }
    LOG(INFO) << "Dictionary Initialization for DB " << dict_ref.dbId << " DICT_ID "
              << dict_ref.dictId << " took " << timer_stop(clock_begin) << " ms ";
    return (*it_ok.first).second.get();
  }

  boost::filesystem::path base_path_;

  int64_t start_time_;

  std::unordered_map<DictRef, std::unique_ptr<StringDictionary>, DictRef>
      string_dictionaries_;
  mutable mapd_shared_mutex string_dictionaries_mutex_;
};

}  // namespace

std::tuple<int, std::string> parse_command_line(int argc, char** argv) {
  int port = 6277;
  std::string base_path = "";
  std::string config_file("mapd-sds.conf");
  std::string ssl_trust_store = "";
  std::string ssl_trust_password = "";

  namespace po = boost::program_options;

  po::options_description desc("Options");
  desc.add_options()(
      "config", po::value<std::string>(&config_file), "Path to mapd-sds.conf");
  desc.add_options()(
      "path", po::value<std::string>(&base_path), "Base path for dictionary storage");
  desc.add_options()("port", po::value<int>(&port)->default_value(port), "Port number");
  desc.add_options()("cache-string-hash",
                     po::value<bool>(&g_sds_cache_string_hash)
                         ->default_value(g_sds_cache_string_hash)
                         ->implicit_value(true),
                     "Enable chache to store hashes in string dictionary server");
  desc.add_options()(
      "ssl-trust-store",
      po::value<std::string>(&ssl_trust_store)->default_value(std::string("")),
      "SSL Validated public cert as a java trust store.");
  desc.add_options()(
      "ssl-trust-password",
      po::value<std::string>(&ssl_trust_password)->default_value(std::string("")),
      "SSL java trust store password.");

  po::variables_map vm;

  po::store(po::command_line_parser(argc, argv).options(desc).run(), vm);
  po::notify(vm);
  if (vm.count("config")) {
    std::ifstream settings_file(config_file);
    po::store(po::parse_config_file(settings_file, desc, true), vm);
    po::notify(vm);
    settings_file.close();
  }

  if (!vm.count("path")) {
    std::cerr << "Base path for dictionary storage required, option --path" << std::endl;
    exit(1);
  }
  boost::algorithm::trim_if(base_path, boost::is_any_of("\"'"));
  if (!boost::filesystem::exists(base_path)) {
    std::cerr << "Base path for dictionary storage does not exist: " << base_path
              << std::endl;
    exit(1);
  }

  return std::make_tuple(port, base_path);
}

void init_logging(const std::string& base_path, char* argv0) {
  const auto log_path = boost::filesystem::path(base_path) / "omnisci_log";
  (void)boost::filesystem::create_directory(log_path);
  FLAGS_log_dir = log_path.c_str();
  FLAGS_logbuflevel = -1;
  google::InitGoogleLogging(argv0);
}

void start_string_dictionary_server(const std::string& base_path, int port) {
  auto handler = mapd::make_shared<RemoteStringDictionary>(base_path);

  auto processor = mapd::make_shared<RemoteStringDictionaryProcessor>(handler);

  // start background thread to clean up _DELETE_ME files
  std::atomic<bool> running{true};
  const unsigned int wait_interval =
      300;  // wait time in secs after looking for deleted file before looking again
  std::thread file_delete_thread(
      file_delete, std::ref(running), wait_interval, base_path);

  using namespace ::apache::thrift;
  using namespace ::apache::thrift::concurrency;
  using namespace ::apache::thrift::protocol;
  using namespace ::apache::thrift::server;
  using namespace ::apache::thrift::transport;

  auto server_socket = mapd::make_shared<TServerSocket>(port);
  auto transport_factory = mapd::make_shared<TBufferedTransportFactory>();
  auto protocol_factory = mapd::make_shared<TBinaryProtocolFactory>();
  TThreadedServer server(processor, server_socket, transport_factory, protocol_factory);

  server.serve();

  running = false;
  file_delete_thread.join();
}

int main(int argc, char** argv) {
  int port;
  std::string base_path;
  // TODO: replace this with C++17 structured bindings
  std::tie(port, base_path) = parse_command_line(argc, argv);

  init_logging(base_path, argv[0]);

  LOG(INFO) << "Starting string dictionary server on port " << port;

  start_string_dictionary_server(base_path, port);

  return 0;
}
