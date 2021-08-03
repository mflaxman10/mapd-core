#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TSocket.h>
#include <boost/make_shared.hpp>
#include <boost/make_unique.hpp>
#include <boost/range/adaptor/reversed.hpp>
#include <future>
#include "Catalog/Catalog.h"
#include "LeafAggregator.h"
#include "Logger/Logger.h"
#include "QueryEngine/RelAlgExecutor.h"
#include "QueryEngine/ResultSet.h"
#include "Shared/ThriftClient.h"
#include "Shared/scope.h"
#include "gen-cpp/OmniSci.h"

using apache::thrift::TException;
using apache::thrift::protocol::TBinaryProtocol;
using apache::thrift::transport::TBufferedTransport;
using apache::thrift::transport::TSocket;
using apache::thrift::transport::TTransport;
using apache::thrift::transport::TTransportException;

PersistentLeafClient::PersistentLeafClient(const LeafHostInfo& leaf_host,
                                           const bool with_timeout) noexcept
    : leaf_host_(leaf_host), with_timeout_(with_timeout) {
  connMgr_ = std::make_shared<ThriftClientConnection>();
}

void PersistentLeafClient::update_leaf_host(const LeafHostInfo& new_leaf_host) {
  leaf_host_ = new_leaf_host;
}

const LeafHostInfo& PersistentLeafClient::get_leaf_host() const {
  return leaf_host_;
}

TSessionId PersistentLeafClient::connect(const std::string& user,
                                         const std::string& passwd,
                                         const std::string& dbname) {
  auto client = getClient();
  TSessionId tsid;
  try {
    client->connect(tsid, user, passwd, dbname);
    return tsid;
  } catch (const TTransportException&) {
  }
  client->connect(tsid, user, passwd, dbname);
  return tsid;
}

void PersistentLeafClient::disconnect(const TSessionId session) {
  auto client = getClient();
  client->disconnect(session);
}

void PersistentLeafClient::switch_database(const TSessionId& session,
                                           const std::string& dbname) {
  auto client = getClient();
  client->switch_database(session, dbname);
}

TSessionId PersistentLeafClient::clone_session(const TSessionId session1) {
  auto client = getClient();
  TSessionId session2;
  try {
    client->clone_session(session2, session1);
    return session2;
  } catch (const TTransportException&) {
  }
  client->clone_session(session2, session1);
  return session2;
}

void PersistentLeafClient::interrupt(const TSessionId query_session,
                                     const TSessionId interrupt_session) {
  auto client = getClient();
  client->interrupt(query_session, interrupt_session);
}

void PersistentLeafClient::start_query(TPendingQuery& _return,
                                       const TSessionId leaf_session,
                                       const TSessionId parent_session,
                                       const std::string& query_ra,
                                       const std::string& start_time_str,
                                       const bool just_explain,
                                       std::vector<size_t> outer_fragment_indices) {
  auto client = getClient();
  std::vector<int64_t> outer_frags;
  for (auto idx : outer_fragment_indices) {
    outer_frags.push_back(static_cast<int64_t>(idx));
  }

  client->start_query(_return,
                      leaf_session,
                      parent_session,
                      query_ra,
                      start_time_str,
                      just_explain,
                      outer_frags);
}

void PersistentLeafClient::execute_query_step(TStepResult& _return,
                                              const TPendingQuery& pending_query,
                                              const TSubqueryId subquery_id,
                                              const std::string& start_time_str) {
  auto client = getClient();
  client->execute_query_step(_return, pending_query, subquery_id, start_time_str);
}

void PersistentLeafClient::broadcast_serialized_rows(
    const TSerializedRows& serialized_rows,
    const TRowDescriptor& row_desc,
    const TQueryId query_id,
    const TSubqueryId subquery_id,
    const bool is_final_subquery_result) {
  auto client = getClient();
  client->broadcast_serialized_rows(
      serialized_rows, row_desc, query_id, subquery_id, is_final_subquery_result);
}

void PersistentLeafClient::insert_data(const TSessionId session,
                                       const TInsertData& thrift_insert_data) {
  auto client = getClient();
  std::string ret;
  // Taking an extra step here to see if we can communicate to the leaf as we don't want
  // to retry as not sure if data arrived or not The get_version here is confirming we can
  // actually communicate to the server and re-establishing connection if we cannot.  We
  // may want to consider this 'ping' on some of the other commands
  try {
    client->get_version(ret);
  } catch (const TTransportException& e) {
    LOG(ERROR) << "Exception communicating with leaf retrying, error was " << e.what();
    client->get_version(ret);
  }
  client->insert_data(session, thrift_insert_data);
}

void PersistentLeafClient::checkpoint(const TSessionId session, const int32_t table_id) {
  auto client = getClient();
  client->checkpoint(session, table_id);
}

int32_t PersistentLeafClient::get_table_epoch(const TSessionId session,
                                              const int32_t db_id,
                                              const int32_t table_id) {
  auto client = getClient();
  return client->get_table_epoch(session, db_id, table_id);
}

void PersistentLeafClient::set_table_epoch(const TSessionId session,
                                           const int32_t db_id,
                                           const int32_t table_id,
                                           const int32_t new_epoch) {
  auto client = getClient();
  client->set_table_epoch(session, db_id, table_id, new_epoch);
}

std::vector<TTableEpochInfo> PersistentLeafClient::get_table_epochs(
    const TSessionId session,
    const int32_t db_id,
    const int32_t table_id) {
  auto client = getClient();
  std::vector<TTableEpochInfo> result;
  client->get_table_epochs(result, session, db_id, table_id);
  return result;
}

void PersistentLeafClient::set_table_epochs(const TSessionId session,
                                            const int32_t db_id,
                                            std::vector<TTableEpochInfo> table_epochs) {
  auto client = getClient();
  client->set_table_epochs(session, db_id, table_epochs);
}

void PersistentLeafClient::start_render_query(TPendingRenderQuery& _return,
                                              const TSessionId& session,
                                              const int64_t widget_id,
                                              const int16_t node_idx,
                                              const std::string& vega_json) {
  auto client = getClient();
  client->start_render_query(_return, session, widget_id, node_idx, vega_json);
}

void PersistentLeafClient::execute_next_render_step(
    TRenderStepResult& _return,
    const TPendingRenderQuery& pending_render,
    const TRenderAggDataMap& merged_data) {
  auto client = getClient();
  client->execute_next_render_step(_return, pending_render, merged_data);
}

void PersistentLeafClient::get_result_row_for_pixel(
    TPixelTableRowResult& _return,
    const TSessionId session,
    const int64_t widget_id,
    const TPixel& pixel,
    const std::map<std::string, std::vector<std::string>>& table_col_names,
    const bool column_format,
    const int32_t pixelRadius,
    const std::string& nonce) {
  auto client = getClient();
  client->get_result_row_for_pixel(_return,
                                   session,
                                   widget_id,
                                   pixel,
                                   table_col_names,
                                   column_format,
                                   pixelRadius,
                                   nonce);
}

void PersistentLeafClient::sql_execute(TQueryResult& _return,
                                       const TSessionId session,
                                       const std::string& query_str,
                                       const bool column_format,
                                       const std::string& nonce) {
  auto client = getClient();
  client->sql_execute(_return, session, query_str, column_format, nonce, -1, -1);
}

void PersistentLeafClient::set_execution_mode(const TSessionId session,
                                              const TExecuteMode::type mode) {
  auto client = getClient();
  client->set_execution_mode(session, mode);
}

std::unique_ptr<OmniSciClient> PersistentLeafClient::getClient() {
  const auto transport =
      connMgr_->open_buffered_client_transport(leaf_host_.getHost(),
                                               leaf_host_.getPort(),
                                               leaf_host_.getCACertFile(),
                                               with_timeout_,
                                               leaf_host_.getWithKeepAlive(),
                                               leaf_host_.getConnectTimeout(),
                                               leaf_host_.getRecvTimeout(),
                                               leaf_host_.getSendTimeout());

  try {
    transport->open();
  } catch (const apache::thrift::TException& e) {
    throw apache::thrift::TException(std::string(e.what()) + ": host " +
                                     leaf_host_.getHost() + ", port " +
                                     std::to_string(leaf_host_.getPort()));
  }
  const auto protocol = std::make_shared<TBinaryProtocol>(transport);
  return std::make_unique<OmniSciClient>(protocol);
}

std::vector<TServerStatus> PersistentLeafClient::get_leaf_status(
    const TSessionId session) {
  auto client = getClient();
  std::vector<TServerStatus> result;

  client->get_status(result, session);
  return result;
}

std::vector<TTableMeta> PersistentLeafClient::get_leaf_tables_meta(
    const TSessionId session) {
  auto client = getClient();
  std::vector<TTableMeta> result;
  client->get_tables_meta(result, session);
  return result;
}

TTableDetails PersistentLeafClient::get_leaf_table_details(const TSessionId session,
                                                           std::string tableName) {
  auto client = getClient();
  TTableDetails result;
  client->get_table_details(result, session, tableName);
  return result;
}

std::vector<TNodeMemoryInfo> PersistentLeafClient::get_Leaf_memory(
    const TSessionId session,
    const Data_Namespace::MemoryLevel memory_level) {
  auto client = getClient();
  std::vector<TNodeMemoryInfo> result;
  std::string mem_level =
      (memory_level == Data_Namespace::MemoryLevel::GPU_LEVEL) ? "gpu" : "cpu";

  client->get_memory(result, session, mem_level);
  for (size_t idx = 0; idx < result.size(); ++idx) {
    result[idx].host_name = get_leaf_host().getHost();
  }
  return result;
}

TClusterHardwareInfo PersistentLeafClient::get_hardware_info(const TSessionId session) {
  auto client = getClient();
  TClusterHardwareInfo result;
  client->get_hardware_info(result, session);
  result.hardware_info[0].host_name = get_leaf_host().getHost();
  return result;
}

TTableMeta PersistentLeafClient::check_table_consistency(const TSessionId session,
                                                         const int32_t table_id) {
  auto client = getClient();
  TTableMeta result;
  client->check_table_consistency(result, session, table_id);
  return result;
}

void PersistentLeafClient::clear_cpu_memory(const TSessionId session) {
  auto client = getClient();
  client->clear_cpu_memory(session);
}

void PersistentLeafClient::clear_gpu_memory(const TSessionId session) {
  auto client = getClient();
  client->clear_gpu_memory(session);
}

void PersistentLeafClient::set_cur_session(const TSessionId parent_session,
                                           const TSessionId leaf_session,
                                           const std::string& start_time_str,
                                           const std::string& label,
                                           bool for_running_query_kernel) {
  auto client = getClient();
  client->set_cur_session(
      parent_session, leaf_session, start_time_str, label, for_running_query_kernel);
}

void PersistentLeafClient::invalidate_cur_session(const TSessionId parent_session,
                                                  const TSessionId leaf_session,
                                                  const std::string& start_time_str,
                                                  const std::string& label,
                                                  bool for_running_query_kernel) {
  auto client = getClient();
  client->invalidate_cur_session(
      parent_session, leaf_session, start_time_str, label, for_running_query_kernel);
}

TLicenseInfo PersistentLeafClient::set_license_key(const std::string& key,
                                                   const std::string& nonce) {
  auto client = getClient();
  TLicenseInfo result;
  TSessionId session("unknown");
  client->set_license_key(result, session, key, nonce);
  return result;
}

size_t PersistentLeafClient::query_get_outer_fragment_count(
    const TSessionId session,
    const std::string& sql_query) {
  auto client = getClient();
  auto count = client->query_get_outer_fragment_count(session, sql_query);
  return static_cast<size_t>(count);
}
