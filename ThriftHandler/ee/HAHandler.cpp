
/*
 * File:   HAHandler.cpp
 * Author: michael
 *
 * Created on Jan 1, 2017, 12:40 PM
 */

#include "HAHandler.h"
#include "KafkaMgr.h"
#include "Shared/Logger.h"
#include "Shared/mapd_shared_ptr.h"
#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

HAHandler::HAHandler(MapDParameters& mapd_parameters,
                     mapd::shared_ptr<MapDHandler>& mapd_handler)
    : mapd_handler_(mapd_handler), mapd_parameters_(mapd_parameters) {
  LOG(INFO) << " HAHandler starting";
  // create kafka object and start kafka consumer thread
  kafka_ = mapd::make_shared<KafkaMgr>(mapd_parameters.ha_group_id,
                                       mapd_parameters.ha_unique_server_id,
                                       mapd_parameters.ha_brokers,
                                       mapd_handler_);
  kafka_->start_consumer();
  LOG(INFO) << " HAHandler started";
};

HAHandler::~HAHandler() {
  LOG(INFO) << " HAHandler stopping";
};

std::string HAHandler::getUUID() {
  boost::uuids::uuid uuid1 = generator_();
  return boost::uuids::to_string(uuid1);
}

template <typename T>
inline rapidjson::Value serializeThrift(T obj, rapidjson::Document& d) {
  rapidjson::Value ret;

  auto buffer = mapd::make_shared<apache::thrift::transport::TMemoryBuffer>();
  auto proto = mapd::make_shared<apache::thrift::protocol::TBinaryProtocol>(buffer);

  uint8_t** serialized_bytes = reinterpret_cast<uint8_t**>(malloc(sizeof(uint8_t*)));
  uint32_t num_bytes = 0;
  obj.write(proto.get());
  buffer->getBuffer(serialized_bytes, &num_bytes);

  char* b = reinterpret_cast<char*>(*serialized_bytes);

  ret.SetString(b, num_bytes, d.GetAllocator());
  return ret;
}

void addString(rapidjson::Document& d,
               const std::string& name,
               const std::string& value) {
  rapidjson::Value valueV;
  valueV.SetString(value.c_str(), d.GetAllocator());
  rapidjson::Value nameV;
  nameV.SetString(name.c_str(), d.GetAllocator());
  d.AddMember(nameV, valueV, d.GetAllocator());
}

void addInt(rapidjson::Document& d, const std::string& name, const int value) {
  rapidjson::Value valueV;
  valueV.SetInt(value);
  rapidjson::Value nameV;
  nameV.SetString(name.c_str(), d.GetAllocator());
  d.AddMember(nameV, valueV, d.GetAllocator());
}

void addBoolean(rapidjson::Document& d, const std::string& name, const bool value) {
  rapidjson::Value valueV;
  valueV.SetBool(value);
  rapidjson::Value nameV;
  nameV.SetString(name.c_str(), d.GetAllocator());
  d.AddMember(nameV, valueV, d.GetAllocator());
}

void addStringVector(rapidjson::Document& d,
                     const std::string& name,
                     const std::vector<std::string>& values) {
  rapidjson::Value valueV(rapidjson::kArrayType);
  rapidjson::Document::AllocatorType& allocator = d.GetAllocator();
  for (const auto& value : values) {
    rapidjson::Value temp;
    temp.SetString(value.c_str(), allocator);
    valueV.PushBack(temp, allocator);
  }
  rapidjson::Value nameV;
  nameV.SetString(name.c_str(), allocator);
  d.AddMember(nameV, valueV, allocator);
}

void addPermissions(rapidjson::Document& d,
                    const std::string& name,
                    const TDashboardPermissions& permissions) {
  // we use an array of bools to represent TDashboardPermissions. We make sure to read and
  // write in order the permissions are defined.
  rapidjson::Value valueV(rapidjson::kArrayType);
  rapidjson::Document::AllocatorType& allocator = d.GetAllocator();

  rapidjson::Value create_;
  create_.SetBool(permissions.create_);
  valueV.PushBack(create_, allocator);

  rapidjson::Value delete_;
  delete_.SetBool(permissions.delete_);
  valueV.PushBack(delete_, allocator);

  rapidjson::Value view_;
  view_.SetBool(permissions.view_);
  valueV.PushBack(view_, allocator);

  rapidjson::Value edit_;
  edit_.SetBool(permissions.edit_);
  valueV.PushBack(edit_, allocator);

  rapidjson::Value nameV;
  nameV.SetString(name.c_str(), allocator);
  d.AddMember(nameV, valueV, allocator);
}

std::string serializeJson(rapidjson::Document& d) {
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  d.Accept(writer);
  std::string t(buffer.GetString());
  VLOG(1) << " Serialized output " << t;
  return t;
}

rapidjson::Document HAHandler::getDocument(const int32_t msg_type,
                                           const std::string uuid,
                                           const TSessionId& session) {
  rapidjson::Document d;
  d.SetObject();
  addString(d, K_UUID, uuid);
  d.AddMember(K_MSG_TYPE, msg_type, d.GetAllocator());
  addString(d, K_SESSION_ID, session);
  Catalog_Namespace::SessionInfo session_info = mapd_handler_->get_session_copy(session);
  addString(d, K_DB_NAME, session_info.getCatalog().getCurrentDB().dbName);
  addString(d, K_USER_NAME, session_info.get_currentUser().userName);
  return d;
}

void HAHandler::connect(TSessionId& session,
                        const std::string& user,
                        const std::string& passwd,
                        const std::string& dbname) {
  mapd_handler_->connect(session, user, passwd, dbname);
};

void HAHandler::disconnect(const TSessionId& session) {
  mapd_handler_->disconnect(session);
};

void HAHandler::switch_database(const TSessionId& session, const std::string& dbname) {
  mapd_handler_->switch_database(session, dbname);
}

void HAHandler::interrupt(const TSessionId& session) {
  mapd_handler_->interrupt(session);
};

void HAHandler::get_server_status(TServerStatus& _return, const TSessionId& session) {
  mapd_handler_->get_server_status(_return, session);
};

void HAHandler::get_status(std::vector<TServerStatus>& _return,
                           const TSessionId& session) {
  mapd_handler_->get_status(_return, session);
};

void HAHandler::get_session_info(TSessionInfo& _return, const TSessionId& session) {
  mapd_handler_->get_session_info(_return, session);
};

void HAHandler::sql_execute(TQueryResult& _return,
                            const TSessionId& session,
                            const std::string& query,
                            const bool column_format,
                            const std::string& nonce,
                            const int32_t first_n,
                            const int32_t at_most_n) {
  // check if we are running an update operation that needs to be
  // replicated
  ParserWrapper pw{query};
  if ((!pw.is_ddl && !pw.is_update_dml) || pw.is_copy_to) {
    return mapd_handler_->sql_execute(
        _return, session, query, column_format, nonce, first_n, at_most_n);
  }

  if (pw.is_copy) {
    // need to check if file is on shared file system
    if (query.find(mapd_parameters_.ha_shared_data) == std::string::npos) {
      TMapDException ex;
      ex.error_msg = std::string("HA mode must COPY FROM file on shared data path " +
                                 mapd_parameters_.ha_shared_data);
      LOG(ERROR) << ex.error_msg;
      throw ex;
    }
  }

  // We are now dealing with a some form of update statement
  // decide if async or not
  // all ddl is exclusive
  // UPDATE and COPY TO can be in parallel
  // todo
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_EXECUTE_SQL, uuid_str, session);

  addString(d, K_QUERY, query);

  std::string t = serializeJson(d);

  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->sql_execute(
        _return, session, query, column_format, nonce, first_n, at_most_n);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::sql_execute_gdf(TDataFrame& _return,
                                const TSessionId& session,
                                const std::string& query,
                                const int32_t device_id,
                                const int32_t first_n) {
  mapd_handler_->sql_execute_gdf(_return, session, query, device_id, first_n);
};

void HAHandler::sql_validate(TTableDescriptor& _return,
                             const TSessionId& session,
                             const std::string& query) {
  mapd_handler_->sql_validate(_return, session, query);
};

void HAHandler::get_completion_hints(std::vector<TCompletionHint>& hints,
                                     const TSessionId& session,
                                     const std::string& sql,
                                     const int cursor) {
  mapd_handler_->get_completion_hints(hints, session, sql, cursor);
}

void HAHandler::get_table_descriptor(TTableDescriptor& _return,
                                     const TSessionId& session,
                                     const std::string& table_name) {
  mapd_handler_->get_table_descriptor(_return, session, table_name);
};

void HAHandler::get_row_descriptor(TRowDescriptor& _return,
                                   const TSessionId& session,
                                   const std::string& table_name) {
  mapd_handler_->get_row_descriptor(_return, session, table_name);
};

void HAHandler::get_frontend_view(TFrontendView& _return,
                                  const TSessionId& session,
                                  const std::string& view_name) {
  mapd_handler_->get_frontend_view(_return, session, view_name);
};

void HAHandler::delete_frontend_view(const TSessionId& session,
                                     const std::string& view_name) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_DELETE_FRONTEND_VIEW, uuid_str, session);

  addString(d, K_VIEW_NAME, view_name);

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->delete_frontend_view(session, view_name);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::get_tables(std::vector<std::string>& _return, const TSessionId& session) {
  mapd_handler_->get_tables(_return, session);
};

void HAHandler::get_physical_tables(std::vector<std::string>& _return,
                                    const TSessionId& session) {
  mapd_handler_->get_physical_tables(_return, session);
};

void HAHandler::get_views(std::vector<std::string>& _return, const TSessionId& session) {
  mapd_handler_->get_views(_return, session);
};

void HAHandler::get_tables_meta(std::vector<TTableMeta>& _return,
                                const TSessionId& session) {
  mapd_handler_->get_tables_meta(_return, session);
}

void HAHandler::get_users(std::vector<std::string>& _return, const TSessionId& session) {
  mapd_handler_->get_users(_return, session);
};

void HAHandler::get_databases(std::vector<TDBInfo>& _return, const TSessionId& session) {
  mapd_handler_->get_databases(_return, session);
};

void HAHandler::get_frontend_views(std::vector<TFrontendView>& _return,
                                   const TSessionId& session) {
  mapd_handler_->get_frontend_views(_return, session);
};

void HAHandler::set_execution_mode(const TSessionId& session,
                                   const TExecuteMode::type mode) {
  mapd_handler_->set_execution_mode(session, mode);
};

void HAHandler::get_version(std::string& _return) {
  mapd_handler_->get_version(_return);
};

void HAHandler::get_memory(std::vector<TNodeMemoryInfo>& _return,
                           const TSessionId& session,
                           const std::string& memory_level) {
  mapd_handler_->get_memory(_return, session, memory_level);
};

void HAHandler::get_hardware_info(TClusterHardwareInfo& _return,
                                  const TSessionId& session) {
  mapd_handler_->get_hardware_info(_return, session);
}

void HAHandler::load_table_binary(const TSessionId& session,
                                  const std::string& table_name,
                                  const std::vector<TRow>& rows) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_LOAD_TABLE_BINARY, uuid_str, session);

  addString(d, K_TABLE_NAME, table_name);

  rapidjson::Value a(rapidjson::kArrayType);
  for (auto row : rows) {
    a.PushBack(serializeThrift(row, d), d.GetAllocator());
  };
  d.AddMember(K_TROW_VECTOR, a, d.GetAllocator());

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->load_table_binary(session, table_name, rows);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::load_table(const TSessionId& session,
                           const std::string& table_name,
                           const std::vector<TStringRow>& rows) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_LOAD_TABLE, uuid_str, session);

  addString(d, K_TABLE_NAME, table_name);

  rapidjson::Value a(rapidjson::kArrayType);
  for (auto row : rows) {
    a.PushBack(serializeThrift(row, d), d.GetAllocator());
  };
  d.AddMember(K_TSTRINGROW_VECTOR, a, d.GetAllocator());

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->load_table(session, table_name, rows);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::render_vega(TRenderResult& _return,
                            const TSessionId& session,
                            const int64_t widget_id,
                            const std::string& vega_json,
                            const int32_t compression_level,
                            const std::string& nonce) {
  mapd_handler_->render_vega(
      _return, session, widget_id, vega_json, compression_level, nonce);
};

void HAHandler::create_frontend_view(const TSessionId& session,
                                     const std::string& view_name,
                                     const std::string& view_state,
                                     const std::string& image_hash,
                                     const std::string& view_metadata) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_CREATE_FRONTEND_VIEW, uuid_str, session);

  addString(d, K_VIEW_NAME, view_name);
  addString(d, K_VIEW_STATE, view_state);
  addString(d, K_IMAGE_HASH, image_hash);
  addString(d, K_VIEW_METADATA, view_metadata);

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->create_frontend_view(
        session, view_name, view_state, image_hash, view_metadata);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::detect_column_types(TDetectResult& _return,
                                    const TSessionId& session,
                                    const std::string& file_name,
                                    const TCopyParams& copy_params) {
  mapd_handler_->detect_column_types(_return, session, file_name, copy_params);
};

void HAHandler::create_table(const TSessionId& session,
                             const std::string& table_name,
                             const TRowDescriptor& row_desc,
                             const TFileType::type file_type,
                             const TCreateParams& create_params) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_CREATE_TABLE, uuid_str, session);

  addString(d, K_TABLE_NAME, table_name);

  rapidjson::Value a(rapidjson::kArrayType);
  for (auto rd : row_desc) {
    a.PushBack(serializeThrift(rd, d), d.GetAllocator());
  };
  d.AddMember(K_TROWDESCRIPTOR, a, d.GetAllocator());

  d.AddMember(K_TABLE_TYPE, file_type, d.GetAllocator());

  d.AddMember(K_TCREATEPARAMS, serializeThrift(create_params, d), d.GetAllocator());

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->create_table(session, table_name, row_desc, file_type, create_params);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::import_table(const TSessionId& session,
                             const std::string& table_name,
                             const std::string& file_name,
                             const TCopyParams& copy_params) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_IMPORT_TABLE, uuid_str, session);

  addString(d, K_TABLE_NAME, table_name);
  // TODO MAT File name must be on the shared resilent filesystem
  // Must do check here before proceeding
  addString(d, K_FILE_NAME, file_name);
  d.AddMember(K_TCOPYPARAMS, serializeThrift(copy_params, d), d.GetAllocator());

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->import_table(session, table_name, file_name, copy_params);
    ;
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::import_table_status(TImportStatus& _return,
                                    const TSessionId& session,
                                    const std::string& import_id) {
  mapd_handler_->import_table_status(_return, session, import_id);
};

void HAHandler::get_first_geo_file_in_archive(std::string& _return,
                                              const TSessionId& session,
                                              const std::string& archive_path,
                                              const TCopyParams& copy_params) {
  mapd_handler_->get_first_geo_file_in_archive(
      _return, session, archive_path, copy_params);
}

void HAHandler::get_all_files_in_archive(std::vector<std::string>& _return,
                                         const TSessionId& session,
                                         const std::string& archive_path,
                                         const TCopyParams& copy_params) {
  mapd_handler_->get_all_files_in_archive(_return, session, archive_path, copy_params);
}

void HAHandler::get_layers_in_geo_file(std::vector<TGeoFileLayerInfo>& _return,
                                       const TSessionId& session,
                                       const std::string& file_name,
                                       const TCopyParams& copy_params) {
  mapd_handler_->get_layers_in_geo_file(_return, session, file_name, copy_params);
}

void HAHandler::get_link_view(TFrontendView& _return,
                              const TSessionId& session,
                              const std::string& link) {
  mapd_handler_->get_link_view(_return, session, link);
};

void HAHandler::create_link(std::string& _return,
                            const TSessionId& session,
                            const std::string& view_state,
                            const std::string& view_metadata) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_CREATE_LINK, uuid_str, session);

  addString(d, K_VIEW_STATE, view_state);
  addString(d, K_VIEW_METADATA, view_metadata);

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->create_link(_return, session, view_state, view_metadata);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::get_result_row_for_pixel(
    TPixelTableRowResult& _return,
    const TSessionId& session,
    const int64_t widget_id,
    const TPixel& pixel,
    const std::map<std::string, std::vector<std::string>>& table_col_names,
    const bool column_format,
    const int32_t pixelRadius,
    const std::string& nonce) {
  mapd_handler_->get_result_row_for_pixel(_return,
                                          session,
                                          widget_id,
                                          pixel,
                                          table_col_names,
                                          column_format,
                                          pixelRadius,
                                          nonce);
};

void HAHandler::get_roles(std::vector<std::string>& roles, const TSessionId& session) {
  return mapd_handler_->get_roles(roles, session);
}

bool HAHandler::has_object_privilege(const TSessionId& sessionId,
                                     const std::string& granteeName,
                                     const std::string& objectName,
                                     const TDBObjectType::type object_type,
                                     const TDBObjectPermissions& permissions) {
  return mapd_handler_->has_object_privilege(
      sessionId, granteeName, objectName, object_type, permissions);
}

void HAHandler::get_db_objects_for_grantee(std::vector<TDBObject>& TDBObjectsForRole,
                                           const TSessionId& session,
                                           const std::string& roleName) {
  return mapd_handler_->get_db_objects_for_grantee(TDBObjectsForRole, session, roleName);
}

void HAHandler::get_db_object_privs(std::vector<TDBObject>& TDBObjects,
                                    const TSessionId& session,
                                    const std::string& objectName,
                                    const TDBObjectType::type type) {
  return mapd_handler_->get_db_object_privs(TDBObjects, session, objectName, type);
}

void HAHandler::get_all_roles_for_user(std::vector<std::string>& roles,
                                       const TSessionId& session,
                                       const std::string& userName) {
  return mapd_handler_->get_all_roles_for_user(roles, session, userName);
}

void HAHandler::start_heap_profile(const TSessionId& session) {
  mapd_handler_->start_heap_profile(session);
};

void HAHandler::stop_heap_profile(const TSessionId& session) {
  mapd_handler_->stop_heap_profile(session);
};

void HAHandler::get_heap_profile(std::string& _return, const TSessionId& session) {
  mapd_handler_->get_heap_profile(_return, session);
};

void HAHandler::import_geo_table(const TSessionId& session,
                                 const std::string& table_name,
                                 const std::string& file_name,
                                 const TCopyParams& copy_params,
                                 const TRowDescriptor& row_desc,
                                 const TCreateParams& create_params) {
  std::string uuid_str = getUUID();
  rapidjson::Document d = getDocument(MSG_IMPORT_GEO_TABLE, uuid_str, session);

  addString(d, K_TABLE_NAME, table_name);
  // TODO MAT File name must be on the shared resilent filesystem
  // Must do check here before proceeding
  addString(d, K_FILE_NAME, file_name);
  d.AddMember(K_TCOPYPARAMS, serializeThrift(copy_params, d), d.GetAllocator());

  rapidjson::Value a(rapidjson::kArrayType);
  for (auto rd : row_desc) {
    a.PushBack(serializeThrift(rd, d), d.GetAllocator());
  };
  d.AddMember(K_TROWDESCRIPTOR, a, d.GetAllocator());

  std::string t = serializeJson(d);
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    mapd_handler_->import_geo_table(
        session, table_name, file_name, copy_params, row_desc, create_params);
  } else {
    TMapDException ex;
    ex.error_msg = "HA mode: message failed to be processed by the replica";
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
};

void HAHandler::check_table_consistency(TTableMeta& _return,
                                        const TSessionId& session,
                                        const int32_t table_id) {
  // TODO: implement this method
  mapd_handler_->check_table_consistency(_return, session, table_id);
}

void HAHandler::start_query(TPendingQuery& _return,
                            const TSessionId& session,
                            const std::string& query_ra,
                            const bool just_explain) {
  mapd_handler_->start_query(_return, session, query_ra, just_explain);
};

void HAHandler::execute_first_step(TStepResult& _return,
                                   const TPendingQuery& pending_query) {
  mapd_handler_->execute_first_step(_return, pending_query);
};

void HAHandler::broadcast_serialized_rows(const TSerializedRows& serialized_rows,
                                          const TRowDescriptor& row_desc,
                                          const TQueryId query_id) {
  mapd_handler_->broadcast_serialized_rows(serialized_rows, row_desc, query_id);
};

void HAHandler::insert_data(const TSessionId& session, const TInsertData& insert_data) {
  // Understand this is only called for Distributed nodes directly
  // doesn't make sense currently to replicate below the aggregator
  mapd_handler_->insert_data(session, insert_data);
};

void HAHandler::start_render_query(TPendingRenderQuery& _return,
                                   const TSessionId& session,
                                   const int64_t widget_id,
                                   const int16_t node_idx,
                                   const std::string& vega_json) {
  mapd_handler_->start_render_query(_return, session, widget_id, node_idx, vega_json);
}

void HAHandler::execute_next_render_step(TRenderStepResult& _return,
                                         const TPendingRenderQuery& pending_render,
                                         const TRenderAggDataMap& merged_data) {
  mapd_handler_->execute_next_render_step(_return, pending_render, merged_data);
}

void HAHandler::clear_cpu_memory(const TSessionId& session) {
  mapd_handler_->clear_cpu_memory(session);
};

void HAHandler::get_table_details(TTableDetails& _return,
                                  const TSessionId& session,
                                  const std::string& table_name) {
  mapd_handler_->get_table_details(_return, session, table_name);
};

void HAHandler::clear_gpu_memory(const TSessionId& session) {
  mapd_handler_->clear_gpu_memory(session);
};

void HAHandler::get_internal_table_details(TTableDetails& _return,
                                           const TSessionId& session,
                                           const std::string& table_name) {
  mapd_handler_->get_internal_table_details(_return, session, table_name);
};

void HAHandler::set_table_epoch(const TSessionId& session,
                                const int db_id,
                                const int table_id,
                                const int new_epoch) {
  TMapDException ex;
  ex.error_msg = "HA mode: set table epoch not possible here, contact support.";
  LOG(ERROR) << ex.error_msg;
  throw ex;
};

void HAHandler::set_table_epoch_by_name(const TSessionId& session,
                                        const std::string& table_name,
                                        const int new_epoch) {
  TMapDException ex;
  ex.error_msg = "HA mode: set table epoch not possible here, contact support.";
  LOG(ERROR) << ex.error_msg;
  throw ex;
};

int32_t HAHandler::get_table_epoch(const TSessionId& session,
                                   const int32_t db_id,
                                   const int32_t table_id) {
  return mapd_handler_->get_table_epoch(session, db_id, table_id);
}

int32_t HAHandler::get_table_epoch_by_name(const TSessionId& session,
                                           const std::string& table_name) {
  return mapd_handler_->get_table_epoch_by_name(session, table_name);
}

void HAHandler::set_license_key(TLicenseInfo& _return,
                                const TSessionId& session,
                                const std::string& key,
                                const std::string& nonce) {
  rapidjson::Document d;
  d.SetObject();

  // Check for license claims locally before setting the license locally first
  const auto current_license_is_valid = mapd_handler_->license_claims_.inStandardPeriod();
  if (current_license_is_valid) {
    Catalog_Namespace::SessionInfo session_info =
        mapd_handler_->get_session_copy(session);
    addString(d, K_DB_NAME, session_info.getCatalog().getCurrentDB().dbName);
    addString(d, K_USER_NAME, session_info.get_currentUser().userName);
  }

  const auto uuid_str = getUUID();

  addString(d, K_UUID, uuid_str);
  d.AddMember(K_MSG_TYPE, MSG_SET_LICENSE_KEY, d.GetAllocator());
  addString(d, K_SESSION_ID, session);

  addString(d, K_LICENSE_KEY, key);

  const auto t = serializeJson(d);

  // we're here which means the set_license_key was successful on replicas with correct
  // user
  if (kafka_->send_message_confirm_local_receipt(uuid_str, t)) {
    if (current_license_is_valid) {
      Catalog_Namespace::SessionInfo session_info =
          mapd_handler_->get_session_copy(session);

      TSessionId session;
      const auto user_name = session_info.get_currentUser().userName;
      const auto db_name = session_info.getCatalog().getCurrentDB().dbName;
      mapd_handler_->internal_connect(session, user_name, db_name);
      TLicenseInfo license_info;
      mapd_handler_->set_license_key(license_info, session, key, nonce);
    } else {
      // if license is not in valid period we simply set the license without
      // checking/validating user
      TLicenseInfo license_info;
      mapd_handler_->license_claims_.setNewClaims(key, mapd_handler_->base_data_path_);
    }
    _return.claims.emplace_back(mapd_handler_->license_claims_.getSignedClaims(nonce));
    return;
  }
  TMapDException ex;
  ex.error_msg = "HA mode: message failed to be processed by the replica.";
  LOG(ERROR) << ex.error_msg;
  throw ex;
}

void HAHandler::get_license_claims(TLicenseInfo& _return,
                                   const TSessionId& session,
                                   const std::string& nonce) {
  mapd_handler_->get_license_claims(_return, session, nonce);
}

void HAHandler::get_device_parameters(std::map<std::string, std::string>& _return) {
  mapd_handler_->get_device_parameters(_return);
}

void HAHandler::register_runtime_udf(
    const TSessionId& session,
    const std::string& signatures,
    const std::map<std::string, std::string>& device_ir_map) {
  mapd_handler_->register_runtime_udf(session, signatures, device_ir_map);
}

void HAHandler::sql_execute_df(TDataFrame& _return,
                               const TSessionId& session,
                               const std::string& query,
                               const TDeviceType::type device_type,
                               const int32_t device_id,
                               const int32_t first_n) {
  mapd_handler_->sql_execute_df(_return, session, query, device_type, device_id, first_n);
};

void HAHandler::deallocate_df(const TSessionId& session,
                              const TDataFrame& df,
                              const TDeviceType::type device_type,
                              const int32_t device_id) {
  // TODO: implement this method for localhost
}

// dashboards
void HAHandler::get_dashboard(TDashboard& _return,
                              const TSessionId& session,
                              const int32_t dashboard_id) {
  mapd_handler_->get_dashboard(_return, session, dashboard_id);
}
void HAHandler::get_dashboards(std::vector<TDashboard>& _return,
                               const TSessionId& session) {
  mapd_handler_->get_dashboards(_return, session);
}
int32_t HAHandler::create_dashboard(const TSessionId& session,
                                    const std::string& dashboard_name,
                                    const std::string& dashboard_state,
                                    const std::string& image_hash,
                                    const std::string& dashboard_metadata) {
  const auto uuid_str = getUUID();
  auto d = getDocument(MSG_CREATE_DASHBOARD, uuid_str, session);

  addString(d, K_DASHBOARD_NAME, dashboard_name);
  addString(d, K_DASHBOARD_STATE, dashboard_state);
  addString(d, K_IMAGE_HASH, image_hash);
  addString(d, K_DASHBOARD_METADATA, dashboard_metadata);

  const auto kafka_message = serializeJson(d);

  if (kafka_->send_message_confirm_local_receipt(uuid_str, kafka_message)) {
    // NOTE The dashboard_id might not be consistent if we are not careful.
    // TODO(vraj||michael): check if the dashboard_ids are provably consistant
    return mapd_handler_->create_dashboard(
        session, dashboard_name, dashboard_state, image_hash, dashboard_metadata);

  } else {
    TMapDException ex;
    ex.error_msg = std::string("HA mode: failed to create dashboard on consumer ") +
                   std::string(K_DASHBOARD_NAME) + std::string(" ") +
                   std::string(dashboard_name);

    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
}
void HAHandler::replace_dashboard(const TSessionId& session,
                                  const int32_t dashboard_id,
                                  const std::string& dashboard_name,
                                  const std::string& dashboard_owner,
                                  const std::string& dashboard_state,
                                  const std::string& image_hash,
                                  const std::string& dashboard_metadata) {
  const auto uuid_str = getUUID();
  auto d = getDocument(MSG_REPLACE_DASHBOARD, uuid_str, session);

  addInt(d, K_DASHBOARD_ID, dashboard_id);
  addString(d, K_DASHBOARD_NAME, dashboard_name);
  addString(d, K_DASHBOARD_OWNER, dashboard_owner);
  addString(d, K_DASHBOARD_STATE, dashboard_state);
  addString(d, K_IMAGE_HASH, image_hash);
  addString(d, K_DASHBOARD_METADATA, dashboard_metadata);

  const auto kafka_message = serializeJson(d);

  if (kafka_->send_message_confirm_local_receipt(uuid_str, kafka_message)) {
    // NOTE The dashboard_id might not be consistent if we are not careful.
    // TODO(vraj||michael): check if the dashboard_ids are provably consistant
    return mapd_handler_->replace_dashboard(session,
                                            dashboard_id,
                                            dashboard_name,
                                            dashboard_owner,
                                            dashboard_state,
                                            image_hash,
                                            dashboard_metadata);

  } else {
    TMapDException ex;
    ex.error_msg = std::string("HA mode: failed to replace dashboard on consumer ") +
                   std::string(K_DASHBOARD_NAME) + std::string(" ") +
                   std::string(dashboard_name);
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
}
void HAHandler::delete_dashboard(const TSessionId& session, const int32_t dashboard_id) {
  const auto uuid_str = getUUID();
  auto d = getDocument(MSG_DELETE_DASHBOARD, uuid_str, session);

  addInt(d, K_DASHBOARD_ID, dashboard_id);
  const auto kafka_message = serializeJson(d);

  if (kafka_->send_message_confirm_local_receipt(uuid_str, kafka_message)) {
    mapd_handler_->delete_dashboard(session, dashboard_id);

  } else {
    TMapDException ex;
    ex.error_msg = std::string("HA mode: failed to delete dashboard on consumer ") +
                   std::string(K_DASHBOARD_ID) + std::string(" ") +
                   std::to_string(dashboard_id);
    LOG(ERROR) << ex.error_msg;
    throw ex;
  }
}
void HAHandler::share_dashboard(const TSessionId& session,
                                const int32_t dashboard_id,
                                const std::vector<std::string>& groups,
                                const std::vector<std::string>& objects,
                                const TDashboardPermissions& permissions,
                                const bool grant_role) {
  const auto uuid_str = getUUID();
  auto d = getDocument(MSG_SHARE_DASHBOARD, uuid_str, session);

  addInt(d, K_DASHBOARD_ID, dashboard_id);
  addStringVector(d, K_GROUPS, groups);
  addStringVector(d, K_OBJECTS, objects);
  addPermissions(d, K_DASHBOARD_PERMISSIONS, permissions);
  addBoolean(d, K_GRANT_ROLE, grant_role);
  const auto kafka_message = serializeJson(d);

  if (kafka_->send_message_confirm_local_receipt(uuid_str, kafka_message)) {
    mapd_handler_->share_dashboard(
        session, dashboard_id, groups, objects, permissions, grant_role);
  } else {
    TMapDException ex;
    ex.error_msg = std::string(
                       "HA mode: failed to "
                       "share_dashboard on consumer ") +
                   std::string(K_DASHBOARD_ID) + std::string(" ") +
                   std::to_string(dashboard_id);
    throw ex;
  }
}
void HAHandler::unshare_dashboard(const TSessionId& session,
                                  const int32_t dashboard_id,
                                  const std::vector<std::string>& groups,
                                  const std::vector<std::string>& objects,
                                  const TDashboardPermissions& permissions) {
  const auto uuid_str = getUUID();
  auto d = getDocument(MSG_UNSHARE_DASHBOARD, uuid_str, session);

  addInt(d, K_DASHBOARD_ID, dashboard_id);
  addStringVector(d, K_GROUPS, groups);
  addStringVector(d, K_OBJECTS, objects);
  addPermissions(d, K_DASHBOARD_PERMISSIONS, permissions);
  const auto kafka_message = serializeJson(d);

  if (kafka_->send_message_confirm_local_receipt(uuid_str, kafka_message)) {
    mapd_handler_->unshare_dashboard(session, dashboard_id, groups, objects, permissions);
  } else {
    TMapDException ex;
    ex.error_msg = std::string(
                       "HA mode: failed to "
                       "unshare_dashboard on consumer ") +
                   std::string(K_DASHBOARD_ID) + std::string(" ") +
                   std::to_string(dashboard_id);
    throw ex;
  }
}

void HAHandler::get_dashboard_grantees(std::vector<TDashboardGrantees>& _return,
                                       const TSessionId& session,
                                       const int32_t dashboard_id) {
  mapd_handler_->get_dashboard_grantees(_return, session, dashboard_id);
}

void HAHandler::load_table_binary_columnar(const TSessionId& session,
                                           const std::string& table_name,
                                           const std::vector<TColumn>& cols) {
  // TODO: implement this method
  TMapDException ex;
  ex.error_msg = "HA mode: Unsupported currently";
  LOG(ERROR) << ex.error_msg;
  throw ex;
};

void HAHandler::load_table_binary_arrow(const TSessionId& session,
                                        const std::string& table_name,
                                        const std::string& arrow_stream) {
  // TODO: implement this method
  TMapDException ex;
  ex.error_msg = "HA mode: Unsupported currently";
  LOG(ERROR) << ex.error_msg;
  throw ex;
}

void HAHandler::checkpoint(const TSessionId& session,
                           const int32_t db_id,
                           const int32_t table_id) {
  // TODO: implement this method
  TMapDException ex;
  ex.error_msg = "HA mode: checkpoint unsupported currently";
  LOG(ERROR) << ex.error_msg;
  throw ex;
};
