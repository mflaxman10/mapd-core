#include "Shared/File.h"

#include "OSDependent/heavyai_hostname.h"
#include "StringDictionary.h"
#include "StringOps/StringOpInfo.h"
#include "gen-cpp/RemoteStringDictionary.h"

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/server/TThreadedServer.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TSSLServerSocket.h>
#include <thrift/transport/TSSLSocket.h>
#include <thrift/transport/TServerSocket.h>
#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/filesystem.hpp>
#include <boost/make_unique.hpp>
#include <boost/range/iterator_range.hpp>

// TBinaryProtocol.h > TProtocol.h > winsock2.h > windows.h
#include "Shared/cleanup_global_namespace.h"

#include "Logger/Logger.h"
#include "MapDRelease.h"
#include "SDSProgramOptions.hpp"
#include "Shared/ThriftOutput.h"
#include "Shared/file_delete.h"
#include "Shared/measure.h"

#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>

#if defined(HAVE_DISTRIBUTED_5_0)
#include "Distributed/ee/Cluster.h"
#endif

bool g_sds_cache_string_hash{false};

#if !defined(HAVE_DISTRIBUTED_5_0)
// DUplicated in MapDServer
bool g_enable_thrift_logs{false};
#else
extern bool g_enable_thrift_logs;
#endif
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
    std::lock_guard<std::shared_mutex> write_lock(string_dictionaries_mutex_);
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

  void get_like_i32(std::vector<int32_t>& _return,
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
    _return = getStringDictionary(ref)->getLike<int32_t>(
        pattern, icase, is_simple, escape.front(), generation);
  }

  void get_like_i64(std::vector<int64_t>& _return,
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
    _return = getStringDictionary(ref)->getLike<int64_t>(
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

  void get_bulk(std::vector<int32_t>& _return,
                const std::vector<std::string>& strings,
                const TDictRef& dict_ref) override {
    if (strings.empty()) {
      return;
    }
    _return.resize(strings.size());
    const DictRef ref(dict_ref.dbId, dict_ref.dictId);
    getStringDictionary(ref)->getBulk(strings, &_return[0]);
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

  SqlStringOpKind deserialize_thrift_string_op_kind(
      const TStringOpKind::type thrift_string_op_kind) {
    switch (thrift_string_op_kind) {
      case TStringOpKind::LOWER:
        return SqlStringOpKind::LOWER;
      case TStringOpKind::UPPER:
        return SqlStringOpKind::UPPER;
      case TStringOpKind::INITCAP:
        return SqlStringOpKind::INITCAP;
      case TStringOpKind::SUBSTRING:
        return SqlStringOpKind::SUBSTRING;
      case TStringOpKind::REGEXP_REPLACE:
        return SqlStringOpKind::REGEXP_REPLACE;
      case TStringOpKind::REGEXP_SUBSTR:
        return SqlStringOpKind::REGEXP_SUBSTR;
      case TStringOpKind::REGEXP_COUNT:
        return SqlStringOpKind::REGEXP_COUNT;
      case TStringOpKind::SPLIT_PART:
        return SqlStringOpKind::SPLIT_PART;
      case TStringOpKind::OVERLAY:
        return SqlStringOpKind::OVERLAY;
      case TStringOpKind::REPLACE:
        return SqlStringOpKind::REPLACE;
      case TStringOpKind::TRIM:
        return SqlStringOpKind::TRIM;
      case TStringOpKind::LTRIM:
        return SqlStringOpKind::LTRIM;
      case TStringOpKind::RTRIM:
        return SqlStringOpKind::RTRIM;
      case TStringOpKind::LPAD:
        return SqlStringOpKind::LPAD;
      case TStringOpKind::RPAD:
        return SqlStringOpKind::RPAD;
      case TStringOpKind::REVERSE:
        return SqlStringOpKind::REVERSE;
      case TStringOpKind::REPEAT:
        return SqlStringOpKind::REPEAT;
      case TStringOpKind::CONCAT:
        return SqlStringOpKind::CONCAT;
      case TStringOpKind::RCONCAT:
        return SqlStringOpKind::RCONCAT;
      case TStringOpKind::JSON_VALUE:
        return SqlStringOpKind::JSON_VALUE;
      case TStringOpKind::BASE64_ENCODE:
        return SqlStringOpKind::BASE64_ENCODE;
      case TStringOpKind::BASE64_DECODE:
        return SqlStringOpKind::BASE64_DECODE;
      case TStringOpKind::URL_ENCODE:
        return SqlStringOpKind::URL_ENCODE;
      case TStringOpKind::URL_DECODE:
        return SqlStringOpKind::URL_DECODE;
      case TStringOpKind::LLM_TRANSFORM:
        return SqlStringOpKind::LLM_TRANSFORM;
      case TStringOpKind::TRY_STRING_CAST:
        return SqlStringOpKind::TRY_STRING_CAST;
      case TStringOpKind::POSITION:
        return SqlStringOpKind::POSITION;
      case TStringOpKind::JAROWINKLER_SIMILARITY:
        return SqlStringOpKind::JAROWINKLER_SIMILARITY;
      case TStringOpKind::HASH:
        return SqlStringOpKind::HASH;
      case TStringOpKind::LEVENSHTEIN_DISTANCE:
        return SqlStringOpKind::LEVENSHTEIN_DISTANCE;
      default:
        UNREACHABLE();
    }
    // Not reachable, but makes compiler happy
    return SqlStringOpKind::INVALID;
  }

  StringOps_Namespace::LiteralArgMap deserialize_thrift_string_op_literal_args(
      const std::vector<TStringOpLiteralArg>& thrift_string_op_literal_args) {
    StringOps_Namespace::LiteralArgMap literal_arg_map;
    for (const auto& thrift_string_op_literal_arg : thrift_string_op_literal_args) {
      const size_t literal_idx = thrift_string_op_literal_arg.literal_idx;
      const SQLTypes literal_sql_type =
          thrift_string_op_literal_arg.literal_type == TDictionaryDatumType::STR
              ? kTEXT
              : kBIGINT;
      Datum literal_datum;
      if (literal_sql_type == kTEXT) {
        literal_datum.stringval =
            new std::string(thrift_string_op_literal_arg.val.val.str_val);
      } else {
        literal_datum.bigintval = thrift_string_op_literal_arg.val.val.int_val;
      }
      literal_arg_map.emplace(
          std::make_pair(literal_idx, std::make_pair(literal_sql_type, literal_datum)));
    }
    return literal_arg_map;
  }

  SQLTypeInfo deserialize_thrift_string_op_datum_type(
      const TDictionaryDatumSqlType& thrift_datum_type) {
    switch (thrift_datum_type.type) {
      case TDictionaryDatumType::BOOL:
        return SQLTypeInfo(kBOOLEAN);
      case TDictionaryDatumType::TINYINT:
        return SQLTypeInfo(kTINYINT);
      case TDictionaryDatumType::SMALLINT:
        return SQLTypeInfo(kSMALLINT);
      case TDictionaryDatumType::INT:
        return SQLTypeInfo(kINT);
      case TDictionaryDatumType::BIGINT:
        return SQLTypeInfo(kBIGINT);
      case TDictionaryDatumType::FLOAT:
        return SQLTypeInfo(kFLOAT);
      case TDictionaryDatumType::DOUBLE:
        return SQLTypeInfo(kDOUBLE);
      case TDictionaryDatumType::DECIMAL:
        return SQLTypeInfo(kDECIMAL, thrift_datum_type.dim, thrift_datum_type.scale);
      case TDictionaryDatumType::TIME:
        return SQLTypeInfo(kTIME, thrift_datum_type.dim, thrift_datum_type.scale);
      case TDictionaryDatumType::DATE:
        return SQLTypeInfo(kDATE, thrift_datum_type.dim, thrift_datum_type.scale);
      case TDictionaryDatumType::TIMESTAMP:
        return SQLTypeInfo(kTIMESTAMP, thrift_datum_type.dim, thrift_datum_type.scale);
      case TDictionaryDatumType::STR:
        return SQLTypeInfo(kTEXT);
      default: {
        // Arguably should CHECK here, but want to understand
        // the implications of CHECKING in StringDictionaryServer
        throw std::runtime_error("Unsupported remote string dictionary type");
        return SQLTypeInfo(kTEXT);
      }
    }
  }

  std::vector<StringOps_Namespace::StringOpInfo> deserialize_thrift_string_op_infos(
      const std::vector<TStringOpInfo>& thrift_string_op_infos) {
    std::vector<StringOps_Namespace::StringOpInfo> string_op_infos;
    string_op_infos.reserve(thrift_string_op_infos.size());
    for (const auto& thrift_string_op_info : thrift_string_op_infos) {
      const auto op_kind =
          deserialize_thrift_string_op_kind(thrift_string_op_info.string_op_kind);
      const auto literal_arg_map =
          deserialize_thrift_string_op_literal_args(thrift_string_op_info.literal_args);
      const auto return_ti =
          deserialize_thrift_string_op_datum_type(thrift_string_op_info.return_type);
      StringOps_Namespace::StringOpInfo string_op_info(
          op_kind, return_ti, literal_arg_map);
      string_op_infos.emplace_back(string_op_info);
    }
    return string_op_infos;
  }

  void build_dictionary_translation_map(
      TDictTranslationMap& _return_translation_map,
      const int64_t src_generation,
      const int64_t dest_generation,
      const TDictRef& source_dict_ref,
      const TDictRef& dest_dict_ref,
      const std::vector<TStringOpInfo>& thrift_string_op_infos) override {
    const DictRef s_ref(source_dict_ref.dbId, source_dict_ref.dictId);
    const DictRef d_ref(dest_dict_ref.dbId, dest_dict_ref.dictId);
    CHECK_GE(src_generation, 0L);
    CHECK_GE(dest_generation, 0L);

    _return_translation_map.num_strings_not_translated = 0;
    _return_translation_map.translated_ids.resize(src_generation,
                                                  StringDictionary::INVALID_STR_ID);

    if (src_generation == 0L) {
      return;
    }

    if (dest_generation == 0L) {
      _return_translation_map.num_strings_not_translated = src_generation;
      return;
    }

    auto source_dict = getStringDictionary(s_ref);
    auto dest_dict = getStringDictionary(d_ref);

    // Todo(todd): Consider version of buildDictionaryTranslationMap that doesn't take a
    // callback
    auto dummy_callback = [](const std::string_view& source_string,
                             const int32_t source_string_id) { return true; };
    const auto string_op_infos =
        deserialize_thrift_string_op_infos(thrift_string_op_infos);

    const size_t num_non_translated_strings = source_dict->buildDictionaryTranslationMap(
        dest_dict,
        _return_translation_map.translated_ids.data(),
        src_generation,
        dest_generation,
        false,  // set dest_has_transients to false as we don't do unneccesary proxy
                // lookup callbacks on remote StringDictionaryServer
        dummy_callback,
        string_op_infos);
    _return_translation_map.num_strings_not_translated =
        static_cast<int64_t>(num_non_translated_strings);
  }

  void translate_datums_to_thrift_datums(const std::vector<Datum>& datums,
                                         const SQLTypeInfo& datum_type,
                                         std::vector<TDictionaryDatum>& thrift_datums) {
    const size_t num_datums = datums.size();
    const auto sql_type = datum_type.get_type();
    for (size_t i = 0; i < num_datums; ++i) {
      const Datum& datum = datums[i];
      if (IsNullDatum(datum, datum_type)) {
        thrift_datums[i].is_null = true;
        continue;
      }
      switch (sql_type) {
        case kBOOLEAN: {
          thrift_datums[i].val.int_val = datum.boolval;
          break;
        }
        case kTINYINT: {
          thrift_datums[i].val.int_val = datum.tinyintval;
          break;
        }
        case kSMALLINT: {
          thrift_datums[i].val.int_val = datum.smallintval;
          break;
        }
        case kINT: {
          thrift_datums[i].val.int_val = datum.intval;
          break;
        }
        case kBIGINT:
        case kDECIMAL:
        case kNUMERIC:
        case kTIME:
        case kTIMESTAMP:
        case kDATE: {
          thrift_datums[i].val.int_val = datum.bigintval;
          break;
        }
        case kFLOAT: {
          thrift_datums[i].val.real_val = datum.floatval;
          break;
        }
        case kDOUBLE: {
          thrift_datums[i].val.real_val = datum.doubleval;
          break;
        }
        default: {
          break;
        }
      }
    }
  }

  void build_dictionary_numeric_translation_map(
      std::vector<TDictionaryDatum>& _return_translated_datums,
      const int64_t src_generation,
      const TDictRef& source_dict_ref,
      const std::vector<TStringOpInfo>& thrift_string_op_infos) override {
    const DictRef s_ref(source_dict_ref.dbId, source_dict_ref.dictId);
    CHECK_GE(src_generation, 0L);
    _return_translated_datums.resize(src_generation);

    if (src_generation == 0L) {
      return;
    }
    auto source_dict = getStringDictionary(s_ref);
    const auto string_op_infos =
        deserialize_thrift_string_op_infos(thrift_string_op_infos);
    std::vector<Datum> translated_datums(src_generation);

    source_dict->buildDictionaryNumericTranslationMap(
        reinterpret_cast<Datum*>(translated_datums.data()),
        src_generation,
        string_op_infos);
    const auto& return_ti = string_op_infos.back().getReturnType();
    translate_datums_to_thrift_datums(
        translated_datums, return_ti, _return_translated_datums);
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
    return_.host_name = heavyai::get_hostname();
    return_.version = MAPD_RELEASE;
  }

 private:
  StringDictionary* getStringDictionary(const DictRef& dict_ref) {
    {
      std::shared_lock<std::shared_mutex> read_lock(string_dictionaries_mutex_);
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
    std::lock_guard<std::shared_mutex> write_lock(string_dictionaries_mutex_);
    const auto it = string_dictionaries_.find(dict_ref);
    if (it != string_dictionaries_.end()) {
      return it->second.get();
    }

    const DictRef ref(dict_ref.dbId, dict_ref.dictId);

    auto clock_begin = timer_start();
    const auto it_ok = string_dictionaries_.emplace(
        ref,
        boost::make_unique<StringDictionary>(
            dict_ref, dict_path.string(), is_temp, true, g_sds_cache_string_hash));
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
  mutable std::shared_mutex string_dictionaries_mutex_;
};

}  // namespace

void start_string_dictionary_server(const std::string& base_path,
                                    int port,
                                    const std::string& ssl_cert_file,
                                    const std::string& ssl_key_file) {
  auto handler = std::make_shared<RemoteStringDictionary>(base_path);

  auto processor = std::make_shared<RemoteStringDictionaryProcessor>(handler);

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

  auto server_socket = std::make_shared<TServerSocket>(port);
  auto transport_factory = std::make_shared<TBufferedTransportFactory>();
  auto protocol_factory = std::make_shared<TBinaryProtocolFactory>();

  std::shared_ptr<TSSLSocketFactory> sslSocketFactory =
      std::shared_ptr<TSSLSocketFactory>(
          new TSSLSocketFactory(apache::thrift::transport::SSLProtocol::SSLTLS));

  if (!ssl_cert_file.empty() && !ssl_key_file.empty()) {
    sslSocketFactory->loadCertificate(ssl_cert_file.c_str());
    sslSocketFactory->loadPrivateKey(ssl_key_file.c_str());
    sslSocketFactory->authenticate(false);
    sslSocketFactory->ciphers("ALL:!ADH:!LOW:!EXP:!MD5:@STRENGTH");

    server_socket =
        std::shared_ptr<TServerSocket>(new TSSLServerSocket(port, sslSocketFactory));
    LOG(INFO)
        << " HeavyDB string dictionary server is using encrypted connection. Cert file ["
        << ssl_cert_file << "], key file [" << ssl_key_file << "]";
  }
  TThreadedServer server(processor, server_socket, transport_factory, protocol_factory);

#if defined(HAVE_DISTRIBUTED_5_0)
  if (nullptr != Distributed::Cluster::instance() &&
      Distributed::Cluster::instance()->started()) {
    Distributed::Cluster::instance()->notifyMemberStarted();
  }
#endif

  server.serve();

  running = false;
  file_delete_thread.join();
}

int
#if !defined(HAVE_DISTRIBUTED_5_0)
  main
#else
  startStringDictionaryServer
#endif
(int argc, char** argv)
{
  const SDSProgramOptions options(argc, argv);

  LOG(INFO) << "Starting string dictionary server on port " << options.port;

  if (!g_enable_thrift_logs) {
    heavyai::set_thrift_output_function([](const char* msg) {});
  }

  start_string_dictionary_server(
      options.base_path, options.port, options.ssl_cert_file, options.ssl_key_file);
  return 0;
}

int startStringDictionaryThread(std::string base_path,
                                int port,
                                bool cache_string_hash,
                                const std::string& ssl_cert_file,
                                const std::string& ssl_key_file) {
  g_sds_cache_string_hash = cache_string_hash;
  start_string_dictionary_server(base_path, port, ssl_cert_file, ssl_key_file);
  return 0;
}
