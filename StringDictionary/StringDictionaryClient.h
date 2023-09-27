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

#ifndef STRINGDICTIONARY_STRINGDICTIONARYCLIENT_H
#define STRINGDICTIONARY_STRINGDICTIONARYCLIENT_H

#include "DictRef.h"
#include "LeafHostInfo.h"
#include "Shared/LruCache.h"
#include "Shared/ThriftClient.h"
#include "StringDictionary.h"
#include "StringDictionary/gen-cpp/RemoteStringDictionary.h"
#include "StringDictionary/gen-cpp/string_dictionary_types.h"

#include <thrift/transport/TSSLSocket.h>

// TSSLSocket.h > TSocket.h > TTransport.h >
// Thrift.h > PlatformSocket.h > winsock2.h > windows.h
#include "Shared/cleanup_global_namespace.h"

#include <memory>
#include <mutex>

using namespace ::apache::thrift::transport;

constexpr bool sds_with_keepalive = true;
constexpr size_t sds_conn_timeout = 5000;
constexpr size_t sds_recv_timeout = 10000;
constexpr size_t sds_send_timeout = 10000;

class StringDictionaryClient {
 public:
  StringDictionaryClient(const LeafHostInfo& server_host,
                         const DictRef dict_ref,
                         const bool with_timeout);

  void create(const DictRef dict_ref, const bool is_temp);

  void drop(const DictRef dict_ref);

  int32_t get(const std::string& str);

  void get_string(std::string& _return, const int32_t string_id);

  int64_t storage_entry_count();

  std::vector<int32_t> get_like_i32(const std::string& pattern,
                                    const bool icase,
                                    const bool is_simple,
                                    const char escape,
                                    const int64_t generation);

  std::vector<int64_t> get_like_i64(const std::string& pattern,
                                    const bool icase,
                                    const bool is_simple,
                                    const char escape,
                                    const int64_t generation);

  std::vector<int32_t> get_compare(const std::string& pattern,
                                   const std::string& comp_operator,
                                   const int64_t generation);

  std::vector<int32_t> get_regexp_like(const std::string& pattern,
                                       const char escape,
                                       const int64_t generation);

  template <class String>
  void get_bulk(std::vector<int32_t>& string_ids, const std::vector<String>& strings);

  template <class String>
  void get_or_add_bulk(std::vector<int32_t>& string_ids,
                       const std::vector<String>& strings);

  template <class String>
  void get_or_add_bulk_array(std::vector<std::vector<int32_t>>& string_ids_array,
                             const std::vector<std::vector<String>>& strings_array);

  TDictTranslationMap build_dictionary_translation_map(
      const DictRef dest_dict_ref,
      const int64_t src_generation,
      const int64_t dest_generation,
      const std::vector<StringOps_Namespace::StringOpInfo>& string_op_infos);

  std::vector<TDictionaryDatum> build_dictionary_numeric_translation_map(
      const int64_t src_generation,
      const std::vector<StringOps_Namespace::StringOpInfo>& string_op_infos);

  void populate_string_ids(std::vector<int32_t>& dest_ids,
                           const DictRef dest_dict_ref,
                           const std::vector<int32_t>& source_ids,
                           const DictRef source_dict_ref);
  void populate_string_array_ids(
      std::vector<std::vector<int32_t>>& dest_array_ids,
      const DictRef dest_dict_ref,
      const std::vector<std::vector<int32_t>>& source_array_ids,
      const DictRef source_dict_ref);
  void translate_string_ids(std::vector<int32_t>& dest_ids,
                            const DictRef dest_dict_ref,
                            const std::vector<int32_t>& source_ids,
                            const DictRef source_dict_ref,
                            const int32_t dest_generation);

  bool checkpoint();
  LeafHostInfo getHostInfo() { return server_host_; }
  void update_leaf(const LeafHostInfo& new_host);

  DictRef getDictRef() { return dict_ref_; }
  TDictStatus get_status();

 private:
  void setupClient();

  LeafHostInfo server_host_;
  LruCache<int32_t, std::string> id_to_string_cache_;
  const DictRef dict_ref_;
  const bool with_timeout_;

  std::shared_ptr<ThriftClientConnection> connMgr_;
  std::unique_ptr<RemoteStringDictionaryClient> client_;
  std::mutex client_mutex_;
};

#endif  // STRINGDICTIONARY_STRINGDICTIONARYCLIENT_H
