/*
 * File:   Kafka.h
 * Author: michael
 *
 * Created on January 2, 2017, 1:24 PM
 */

#ifndef KAFKA_H
#define KAFKA_H

#include <librdkafka/rdkafkacpp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <list>
#include <thread>
#include <vector>
#include "../MapDHandler.h"
#include "Shared/mapd_shared_ptr.h"

static const int32_t MSG_EXECUTE_SQL{1};
static const int32_t MSG_CREATE_FRONTEND_VIEW{2};
static const int32_t MSG_DELETE_FRONTEND_VIEW{3};
static const int32_t MSG_CREATE_LINK{4};
static const int32_t MSG_LOAD_TABLE_BINARY{5};
static const int32_t MSG_CREATE_TABLE{6};
static const int32_t MSG_LOAD_TABLE{7};
static const int32_t MSG_IMPORT_GEO_TABLE{8};
static const int32_t MSG_IMPORT_TABLE{9};
static const int32_t MSG_CREATE_DASHBOARD{10};
static const int32_t MSG_REPLACE_DASHBOARD{11};
static const int32_t MSG_DELETE_DASHBOARD{12};
static const int32_t MSG_SHARE_DASHBOARD{13};
static const int32_t MSG_UNSHARE_DASHBOARD{14};
static const int32_t MSG_SET_LICENSE_KEY{15};

#define K_UUID "UUID"
#define K_MSG_TYPE "MSG_TYPE"
#define K_SESSION_ID "SESSION_ID"
#define K_DB_NAME "DB_NAME"
#define K_USER_NAME "USER_NAME"
#define K_QUERY "QUERY"
#define K_VIEW_NAME "VIEW_NAME"
#define K_VIEW_STATE "VIEW_STATE"
#define K_IMAGE_HASH "IMAGE_HASH"
#define K_VIEW_METADATA "VIEW_METADATA"
#define K_TABLE_NAME "TABLE_NAME"
#define K_TROWDESCRIPTOR "TROWDESCRIPTOR"
#define K_TABLE_TYPE "TABLE_TYPE"
#define K_TROW_VECTOR "TROW_VECTOR"
#define K_TSTRINGROW_VECTOR "TSTRINGROW_VECTOR"
#define K_FILE_NAME "FILE_NAME"
#define K_TCOPYPARAMS "TCOPYPARAMS"
#define K_TCREATEPARAMS "TCREATEPARAMS"
#define K_DASHBOARD_NAME "DASHBOARD_NAME"
#define K_DASHBOARD_STATE "DASHBOARD_STATE"
#define K_DASHBOARD_METADATA "DASHBOARD_METADATA"
#define K_DASHBOARD_OWNER "DASHBOARD_OWNER"
#define K_DASHBOARD_ID "DASHBOARD_ID"
#define K_GROUPS "GROUPS"
#define K_OBJECTS "OBJECTS"
#define K_DASHBOARD_PERMISSIONS "DASHBOARD_PERMISSIONS"
#define K_GRANT_ROLE "GRANT_ROLE"
#define K_LICENSE_KEY "LICENSE_KEY"

class KafkaMgr {
 public:
  KafkaMgr(std::string topic,
           std::string client_id,
           std::string broker,
           mapd::shared_ptr<MapDHandler>& mapd_handler);
  virtual ~KafkaMgr();
  void start_consumer();
  bool send_message_confirm_local_receipt(const std::string uuid, const std::string msg);
  void msg_consume(RdKafka::Message* message, void* opaque);

 private:
  void work();
  void create_producer();

  void process_message(const rapidjson::Document&);
  void sql_execute(const rapidjson::Document& document);
  void create_frontend_view(const rapidjson::Document& document);
  void delete_frontend_view(const rapidjson::Document& document);
  void create_link(const rapidjson::Document& document);
  void load_table_binary(const rapidjson::Document& document);
  void create_table(const rapidjson::Document& document);
  void load_table(const rapidjson::Document& document);
  void import_geo_table(const rapidjson::Document& document);
  void import_table(const rapidjson::Document& document);
  void create_dashboard(const rapidjson::Document& document);
  void replace_dashboard(const rapidjson::Document& document);
  void delete_dashboard(const rapidjson::Document& document);
  void share_dashboard(const rapidjson::Document& document);
  void unshare_dashboard(const rapidjson::Document& document);
  void set_license_key(const rapidjson::Document& document);

  std::vector<std::thread> kafka_threads_;
  std::string topic_;
  std::string group_id_;
  std::string brokers_;
  RdKafka::Topic* topicHandle_;

  std::condition_variable cv;
  std::mutex cv_m;

  std::list<std::string> list_sent_uuid_;  // list sent uuids
  std::list<std::string> list_recv_uuid_;  // list received uuids

  RdKafka::Producer* producer_;
  int32_t partition_ = 0;

  mapd::shared_ptr<MapDHandler>& mapd_handler_;
};

#endif /* KAFKA_H */
