/*
 * File:   Kafka.cpp
 * Author: michael
 *
 * Created on February 3, 2017, 1:24 PM
 *
 * Based on sample code from librdkfka
 */

#include "KafkaMgr.h"

#include <getopt.h>
#include <sys/time.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include "Shared/Logger.h"
#include "rapidjson/document.h"
#include "rapidjson/error/en.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

int64_t g_omni_kafka_seek = 0;

static bool run = true;
static bool exit_eof = false;
static int eof_cnt = 0;
static int partition_cnt = 0;
static long msg_cnt = 0;
static int64_t msg_bytes = 0;

template <typename K>
inline K deserializeThrift(const char* cstr, size_t len, K obj) {
  auto buffer =
      mapd::make_shared<apache::thrift::transport::TMemoryBuffer>((uint8_t*)cstr, len);
  auto proto = mapd::make_shared<apache::thrift::protocol::TBinaryProtocol>(buffer);
  K t;
  t.read(proto.get());
  return t;
}

KafkaMgr::KafkaMgr(std::string topic,
                   std::string group_id,
                   std::string broker,
                   mapd::shared_ptr<MapDHandler>& mapd_handler)
    : topic_(topic), group_id_(group_id), brokers_(broker), mapd_handler_(mapd_handler) {
  create_producer();
};

KafkaMgr::~KafkaMgr() {
  for (auto& t : kafka_threads_) {
    t.join();
  }

  while (producer_->outq_len() > 0) {
    LOG(ERROR) << "Waiting for " << producer_->outq_len();
    producer_->poll(1000);
  }

  /*
   * Wait for RdKafka to decommission.
   * This is not strictly needed (with check outq_len() above), but
   * allows RdKafka to clean up all its resources before the application
   * exits so that memory profilers such as valgrind wont complain about
   * memory leaks.
   */
  RdKafka::wait_destroyed(5000);

  delete topicHandle_;
  delete producer_;
}

void KafkaMgr::create_producer() {
  std::string errstr;

  /*
   * Create configuration objects
   */
  RdKafka::Conf* conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
  RdKafka::Conf* tconf = RdKafka::Conf::create(RdKafka::Conf::CONF_TOPIC);

  if (conf->set("compression.codec", "none", errstr) != /* can also be gzip or snappy */
      RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  conf->set("metadata.broker.list", brokers_, errstr);

  if (conf->set("enable.auto.commit", "false", errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  producer_ = RdKafka::Producer::create(conf, errstr);
  if (!producer_) {
    LOG(FATAL) << "Failed to create producer: " << errstr;
  }

  LOG(INFO) << " Created producer " << producer_->name();

  /*
   * Create topic handle.
   */
  topicHandle_ = RdKafka::Topic::create(producer_, topic_, tconf, errstr);
  if (!topicHandle_) {
    LOG(FATAL) << "Failed to create topic handle: " << errstr;
  }
};

// we send a message to kafka and then wait to get that message back from consumer
// this means we are up to date on the queue and can execute this operation
// currently expect to see message within 30 secs
bool KafkaMgr::send_message_confirm_local_receipt(const std::string uuid,
                                                  const std::string msg) {
  // send the message
  producer_->poll(0);

  // state that we are interested in this message for the consumer
  {
    std::unique_lock<std::mutex> lk(cv_m);
    list_sent_uuid_.push_back(uuid);
  }

  /*
   * Produce message
   */
  RdKafka::ErrorCode resp =
      producer_->produce(topicHandle_,
                         partition_,
                         RdKafka::Producer::RK_MSG_COPY /* Copy payload */,
                         const_cast<char*>(msg.c_str()),
                         msg.size(),
                         &uuid,
                         NULL);

  if (resp != RdKafka::ERR_NO_ERROR) {
    LOG(ERROR) << " Produce failed: " << RdKafka::err2str(resp);
    LOG(ERROR) << " Failed message " << uuid << " (" << msg.size() << " bytes)";
    LOG(ERROR) << " First 100 chars " << msg.substr(0, 100);
  } else {
    LOG(INFO) << " Produced message " << uuid << " (" << msg.size() << " bytes)"
              << " First 100 chars " << msg.substr(0, 100);
  }
  producer_->poll(0);

  // now wait until we receive message back on the consumer before we
  // return to the calling send, 30 sec wait for message
  {
    std::unique_lock<std::mutex> lk(cv_m);
    std::chrono::seconds wait_time(30);  // MAT make this configurable TODO.
    // This is the max time we can accept for a local message to become  visible on the
    // local server The assumption here is that processing of larger loads etc are async
    // only ctas is a risk

    if (cv.wait_for(lk, wait_time, [&] {
          return (list_recv_uuid_.end() !=
                  std::find(list_recv_uuid_.begin(), list_recv_uuid_.end(), uuid));
        })) {
      VLOG(1) << "UUID " << uuid << " matches continue and execute local ";
      auto it = std::find(list_recv_uuid_.begin(), list_recv_uuid_.end(), uuid);
      list_recv_uuid_.erase(it);
      return true;
    } else {
      LOG(ERROR) << "Waiting for UUID " << uuid << " timed out.";
      return false;
    }
  }
};

void KafkaMgr::start_consumer() {
  kafka_threads_.emplace_back(&KafkaMgr::work, this);

  LOG(INFO) << "kafka consumer started, running as a part of HA group";
};

class EventCb : public RdKafka::EventCb {
 public:
  void event_cb(RdKafka::Event& event) override {
    switch (event.type()) {
      case RdKafka::Event::EVENT_ERROR:
        LOG(ERROR) << "ERROR (" << RdKafka::err2str(event.err()) << "): " << event.str();
        if (event.err() == RdKafka::ERR__ALL_BROKERS_DOWN) {
          LOG(ERROR) << "All brokers are down, we may need special handling here";
          run = false;
        }
        break;

      case RdKafka::Event::EVENT_STATS:
        VLOG(1) << "\"STATS\": " << event.str();
        break;

      case RdKafka::Event::EVENT_LOG:
        LOG(INFO) << "LOG-" << event.severity() << "-" << event.fac().c_str() << ":"
                  << event.str().c_str();
        break;

      case RdKafka::Event::EVENT_THROTTLE:
        LOG(INFO) << "THROTTLED: " << event.throttle_time() << "ms by "
                  << event.broker_name() << " id " << (int)event.broker_id();
        break;

      default:
        LOG(INFO) << "EVENT " << event.type() << " (" << RdKafka::err2str(event.err())
                  << "): " << event.str();
        break;
    }
  }
};

class RebalanceCb : public RdKafka::RebalanceCb {
 private:
  static void part_list_print(const std::vector<RdKafka::TopicPartition*>& partitions) {
    for (unsigned int i = 0; i < partitions.size(); i++) {
      LOG(INFO) << "\t" << partitions[i]->topic() << "[" << partitions[i]->partition()
                << "]";
    }
  }

 public:
  void rebalance_cb(RdKafka::KafkaConsumer* consumer,
                    RdKafka::ErrorCode err,
                    std::vector<RdKafka::TopicPartition*>& partitions) override {
    LOG(INFO) << "RebalanceCb: " << RdKafka::err2str(err) << ": ";

    part_list_print(partitions);

    if (err == RdKafka::ERR__ASSIGN_PARTITIONS) {
      consumer->assign(partitions);
      partition_cnt = (int)partitions.size();
    } else {
      consumer->unassign();
      partition_cnt = 0;
    }
    eof_cnt = 0;
  }
};

void KafkaMgr::msg_consume(RdKafka::Message* message, void* opaque) {
  switch (message->err()) {
    case RdKafka::ERR__TIMED_OUT:
      break;

    case RdKafka::ERR_NO_ERROR: { /* Real message */
      msg_cnt++;
      msg_bytes += message->len();
      VLOG(1) << "Read msg at offset " << message->offset();
      RdKafka::MessageTimestamp ts;
      ts = message->timestamp();
      if (ts.type != RdKafka::MessageTimestamp::MSG_TIMESTAMP_NOT_AVAILABLE) {
        std::string tsname = "?";
        if (ts.type == RdKafka::MessageTimestamp::MSG_TIMESTAMP_CREATE_TIME) {
          tsname = "create time";
        } else if (ts.type == RdKafka::MessageTimestamp::MSG_TIMESTAMP_LOG_APPEND_TIME) {
          tsname = "log append time";
        }
        VLOG(1) << "Timestamp: " << tsname << " " << ts.timestamp << std::endl;
      }

      char buffer[message->len() + 1];
      sprintf(buffer,
              "%.*s\n",
              static_cast<int>(message->len()),
              static_cast<const char*>(message->payload()));
      VLOG(1) << "Full Message received is :'" << buffer << "'";

      if (message->key()) {
        VLOG(1) << "Key: " << *message->key();
      } else {
        LOG(ERROR) << "NO KEY: This message has no key, all messages should have a key "
                      "this is a bad message";
        LOG(ERROR) << "NO KEY: ignoring this message";
        return;
      }

      rapidjson::Document
          document;  // Default template parameter uses UTF8 and MemoryPoolAllocator.
      document.Parse(buffer);

      if (document.HasParseError()) {
        LOG(ERROR) << "Error(offset " << (unsigned)document.GetErrorOffset()
                   << "): " << GetParseError_En(document.GetParseError());
        LOG(ERROR) << "Failed to parse document ";
      }
      CHECK(document.IsObject());

      // check if this is a locally interesting message
      // a message that this server is processing and needs to respond to interactively
      bool process_interactive = false;
      {
        std::lock_guard<std::mutex> lk(KafkaMgr::cv_m);
        auto it =
            std::find(list_sent_uuid_.begin(), list_sent_uuid_.end(), *message->key());
        if (it != list_sent_uuid_.end()) {
          list_recv_uuid_.erase(it);

          KafkaMgr::list_recv_uuid_.push_back(*message->key());
          VLOG(1) << "UUID Received is " << *message->key() << " Notifying ";
          KafkaMgr::cv.notify_all();
          process_interactive = true;
        }
      }
      if (!process_interactive) {
        // we need to process the message in background via the ha handler
        process_message(document);
      }
      break;
    }
    case RdKafka::ERR__PARTITION_EOF:
      /* Last message */
      if (exit_eof && ++eof_cnt == partition_cnt) {
        LOG(ERROR) << "%% EOF reached for all " << partition_cnt << " partition(s)";
        run = false;
      }
      break;

    case RdKafka::ERR__UNKNOWN_TOPIC:
    case RdKafka::ERR__UNKNOWN_PARTITION:
      LOG(ERROR) << "Consume failed: " << message->errstr() << std::endl;
      run = false;
      break;

    default:
      /* Errors */
      LOG(ERROR) << "Consume failed: " << message->errstr();
      run = false;
  }
};

class ConsumeCb : public RdKafka::ConsumeCb {
 public:
  void consume_cb(RdKafka::Message& msg, void* opaque) override {
    reinterpret_cast<KafkaMgr*>(opaque)->msg_consume(&msg, opaque);
  }
};

void KafkaMgr::work() {
  std::string errstr;
  std::string topic_str;
  std::string mode;
  std::string debug;
  std::vector<std::string> topics;
  bool do_conf_dump = false;
  int use_ccb = 0;

  RebalanceCb ex_rebalance_cb;

  /*
   * Create configuration objects
   */
  RdKafka::Conf* conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
  RdKafka::Conf* tconf = RdKafka::Conf::create(RdKafka::Conf::CONF_TOPIC);

  conf->set("rebalance_cb", &ex_rebalance_cb, errstr);

  if (conf->set("group.id", group_id_, errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << "could not set  group.id " << errstr;
  }

  if (conf->set("compression.codec", "none", errstr) != /* can also be gzip or snappy */
      RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  if (conf->set("statistics.interval.ms", "1000", errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  if (tconf->set("auto.offset.reset", "earliest", errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  if (conf->set("enable.auto.commit", "false", errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  do_conf_dump = true;

  topics.push_back(topic_);

  LOG(INFO) << "Version " << RdKafka::version_str().c_str();
  LOG(INFO) << RdKafka::version();
  LOG(INFO) << RdKafka::get_debug_contexts().c_str();

  conf->set("metadata.broker.list", brokers_, errstr);

  // debug = "none";
  if (!debug.empty()) {
    if (conf->set("debug", debug, errstr) != RdKafka::Conf::CONF_OK) {
      LOG(FATAL) << errstr;
    }
  }

  ConsumeCb consume_cb;
  use_ccb = 0;
  if (use_ccb) {
    if (conf->set("consume_cb", &consume_cb, errstr) != RdKafka::Conf::CONF_OK) {
      LOG(FATAL) << errstr;
    }
    // need to set the opaque pointer here for the callbacks
    //        rd_kafka_conf_set_opaque(conf, this);
  }

  EventCb ex_event_cb;
  if (conf->set("event_cb", &ex_event_cb, errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  if (conf->set("default_topic_conf", tconf, errstr) != RdKafka::Conf::CONF_OK) {
    LOG(FATAL) << errstr;
  }

  if (do_conf_dump) {
    int pass;

    for (pass = 0; pass < 2; pass++) {
      std::list<std::string>* dump;
      if (pass == 0) {
        dump = conf->dump();
        LOG(INFO) << "# Global config";
        LOG(INFO) << "===============";
      } else {
        dump = tconf->dump();
        LOG(INFO) << "# Topic config";
        LOG(INFO) << "===============";
      }

      for (std::list<std::string>::iterator it = dump->begin(); it != dump->end();) {
        std::string ts = *it;
        it++;
        LOG(INFO) << ts << " = " << *it;
        it++;
      }
      LOG(INFO) << "Dump config finished";
    }
  }
  LOG(INFO) << "FULL Dump config finished";

  delete tconf;

  /*
   * Create consumer using accumulated global configuration.
   */
  RdKafka::KafkaConsumer* consumer = RdKafka::KafkaConsumer::create(conf, errstr);
  if (!consumer) {
    LOG(ERROR) << "Failed to create consumer: " << errstr;
  }

  delete conf;

  LOG(INFO) << " Created consumer " << consumer->name();

  /*
   * Subscribe to topics
   */
  RdKafka::ErrorCode err = consumer->subscribe(topics);
  if (err) {
    LOG(FATAL) << "Failed to subscribe to " << topics.size()
               << " topics: " << RdKafka::err2str(err);
  }

  // seek to proper commit
  if (g_omni_kafka_seek > 0) {
    std::vector<RdKafka::TopicPartition*> partition_offset_to_commit;
    partition_offset_to_commit.emplace_back(
        RdKafka::TopicPartition::create(topic_, partition_, g_omni_kafka_seek));

    // rebalance the kafka cluster
    ex_rebalance_cb.rebalance_cb(
        consumer, RdKafka::ERR__ASSIGN_PARTITIONS, partition_offset_to_commit);

    // get the state of commits from kafka server to the application
    std::vector<RdKafka::TopicPartition*> partition_state;
    consumer->position(partition_state);

    // commit the messages
    consumer->commitSync(partition_offset_to_commit);
  }

  /*
   * Consume messages
   */
  while (run) {
    RdKafka::Message* msg = consumer->consume(10000);
    if (!use_ccb) {
      msg_consume(msg, NULL);
      consumer->commitSync();
    }
    delete msg;
  }

  /*
   * Stop consumer
   */
  consumer->close();
  delete consumer;

  LOG(INFO) << "Consumed " << msg_cnt << " messages (" << msg_bytes << " bytes)";
  LOG(FATAL) << "Consumer shut down, probably due to an error please review logs";
};

void KafkaMgr::load_table(const rapidjson::Document& document) {
  TSessionId session;
  try {
    auto user_name = document[K_USER_NAME].GetString();
    auto db_name = document[K_DB_NAME].GetString();

    mapd_handler_->internal_connect(session, user_name, db_name);
    std::vector<TStringRow> rows;
    for (auto& v : document[K_TSTRINGROW_VECTOR].GetArray()) {
      v.GetString();
      TStringRow t;
      t = deserializeThrift(v.GetString(), v.GetStringLength(), t);
      rows.push_back(t);
    }

    mapd_handler_->load_table(session, document[K_TABLE_NAME].GetString(), rows);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
};

void KafkaMgr::create_frontend_view(const rapidjson::Document& document) {
  TSessionId session;
  mapd_handler_->internal_connect(
      session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());
  mapd_handler_->create_frontend_view(session,
                                      document[K_VIEW_NAME].GetString(),
                                      document[K_VIEW_STATE].GetString(),
                                      document[K_IMAGE_HASH].GetString(),
                                      document[K_VIEW_METADATA].GetString());
  mapd_handler_->disconnect(session);
}

void KafkaMgr::create_table(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());
    TRowDescriptor row_desc;
    for (auto& v : document[K_TROWDESCRIPTOR].GetArray()) {
      v.GetString();
      TColumnType t;
      t = deserializeThrift(v.GetString(), v.GetStringLength(), t);
      row_desc.push_back(t);
    }

    TFileType::type file_type =
        static_cast<TFileType::type>(document[K_TABLE_TYPE].GetInt());

    TCreateParams create_params;
    create_params = deserializeThrift(document[K_TCREATEPARAMS].GetString(),
                                      document[K_TCREATEPARAMS].GetStringLength(),
                                      create_params);

    mapd_handler_->create_table(
        session, document[K_TABLE_NAME].GetString(), row_desc, file_type, create_params);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
};

void KafkaMgr::import_table(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());
    TCopyParams copy_params;
    copy_params = deserializeThrift(document[K_TCOPYPARAMS].GetString(),
                                    document[K_TCOPYPARAMS].GetStringLength(),
                                    copy_params);

    mapd_handler_->import_table(session,
                                document[K_TABLE_NAME].GetString(),
                                document[K_FILE_NAME].GetString(),
                                copy_params);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
};

void KafkaMgr::create_link(const rapidjson::Document& document) {
  TSessionId session;
  std::string _return;
  mapd_handler_->internal_connect(
      session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());
  mapd_handler_->create_link(_return,
                             session,
                             document[K_VIEW_STATE].GetString(),
                             document[K_VIEW_METADATA].GetString());
  mapd_handler_->disconnect(session);
}

void KafkaMgr::load_table_binary(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());
    std::vector<TRow> rows;
    for (auto& v : document[K_TROW_VECTOR].GetArray()) {
      v.GetString();
      TRow t;
      t = deserializeThrift(v.GetString(), v.GetStringLength(), t);
      rows.push_back(t);
    }

    mapd_handler_->load_table_binary(session, document[K_TABLE_NAME].GetString(), rows);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " :" << e.error_msg;
  }
};

void KafkaMgr::import_geo_table(const rapidjson::Document& document) {
  throw std::string("HA: ") + __func__ + std::string(" not supported in HA mode");
}

void KafkaMgr::delete_frontend_view(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());

    mapd_handler_->delete_frontend_view(session, document[K_VIEW_NAME].GetString());

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::sql_execute(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());
    TQueryResult tret;
    mapd_handler_->sql_execute(
        tret, session, document[K_QUERY].GetString(), true, "", -1, -1);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::process_message(const rapidjson::Document& document) {
  LOG(INFO) << "process message for document " << document[K_UUID].GetString();

  int32_t msg_type = document[K_MSG_TYPE].GetInt();
  switch (msg_type) {
    case MSG_EXECUTE_SQL:
      sql_execute(document);
      return;
    case MSG_CREATE_FRONTEND_VIEW:
      create_frontend_view(document);
      return;
    case MSG_DELETE_FRONTEND_VIEW:
      delete_frontend_view(document);
      return;
    case MSG_CREATE_LINK:
      create_link(document);
      return;
    case MSG_LOAD_TABLE_BINARY:
      load_table_binary(document);
      return;
    case MSG_CREATE_TABLE:
      create_table(document);
      return;
    case MSG_LOAD_TABLE:
      load_table(document);
      return;
    case MSG_IMPORT_GEO_TABLE:
      import_geo_table(document);
      return;
    case MSG_IMPORT_TABLE:
      import_table(document);
      return;
    case MSG_CREATE_DASHBOARD:
      create_dashboard(document);
      return;
    case MSG_REPLACE_DASHBOARD:
      replace_dashboard(document);
      return;
    case MSG_DELETE_DASHBOARD:
      delete_dashboard(document);
      return;
    case MSG_SHARE_DASHBOARD:
      share_dashboard(document);
      return;
    case MSG_UNSHARE_DASHBOARD:
      unshare_dashboard(document);
      return;
    case MSG_SET_LICENSE_KEY:
      set_license_key(document);
      return;
  }
  LOG(FATAL) << "Unknown message type received on HA queue : " << msg_type << " UUID "
             << document[K_UUID].GetString();
};

void KafkaMgr::create_dashboard(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());

    mapd_handler_->create_dashboard(session,
                                    document[K_DASHBOARD_NAME].GetString(),
                                    document[K_DASHBOARD_STATE].GetString(),
                                    document[K_IMAGE_HASH].GetString(),
                                    document[K_DASHBOARD_METADATA].GetString());

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::replace_dashboard(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());

    mapd_handler_->replace_dashboard(session,
                                     document[K_DASHBOARD_ID].GetInt(),
                                     document[K_DASHBOARD_NAME].GetString(),
                                     document[K_DASHBOARD_OWNER].GetString(),
                                     document[K_DASHBOARD_STATE].GetString(),
                                     document[K_IMAGE_HASH].GetString(),
                                     document[K_DASHBOARD_METADATA].GetString());

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::delete_dashboard(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());

    mapd_handler_->delete_dashboard(session, document[K_DASHBOARD_ID].GetInt());

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::share_dashboard(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());

    std::vector<std::string> groups;
    for (const auto& group : document[K_GROUPS].GetArray()) {
      groups.emplace_back(group.GetString());
    }
    std::vector<std::string> objects;
    for (const auto& object : document[K_OBJECTS].GetArray()) {
      objects.emplace_back(object.GetString());
    }
    TDashboardPermissions permissions;

    // We read and write the permissions in order of the defined string
    auto permissions_json = document[K_DASHBOARD_PERMISSIONS].GetArray();
    auto itr = permissions_json.begin();
    permissions.create_ = itr++->GetBool();
    permissions.delete_ = itr++->GetBool();
    permissions.view_ = itr++->GetBool();
    permissions.edit_ = itr++->GetBool();

    const auto grant_role = document[K_GRANT_ROLE].GetBool();

    mapd_handler_->share_dashboard(session,
                                   document[K_DASHBOARD_ID].GetInt(),
                                   groups,
                                   objects,
                                   permissions,
                                   grant_role);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::unshare_dashboard(const rapidjson::Document& document) {
  TSessionId session;
  try {
    mapd_handler_->internal_connect(
        session, document[K_USER_NAME].GetString(), document[K_DB_NAME].GetString());

    std::vector<std::string> groups;
    for (const auto& group : document[K_GROUPS].GetArray()) {
      groups.emplace_back(group.GetString());
    }
    std::vector<std::string> objects;
    for (const auto& object : document[K_OBJECTS].GetArray()) {
      objects.emplace_back(object.GetString());
    }
    TDashboardPermissions permissions;

    // We read and write the permissions in order of the defined string
    auto permissions_json = document[K_DASHBOARD_PERMISSIONS].GetArray();
    auto itr = permissions_json.begin();
    permissions.create_ = itr++->GetBool();
    permissions.delete_ = itr++->GetBool();
    permissions.view_ = itr++->GetBool();
    permissions.edit_ = itr++->GetBool();

    mapd_handler_->unshare_dashboard(
        session, document[K_DASHBOARD_ID].GetInt(), groups, objects, permissions);

    mapd_handler_->disconnect(session);
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to " << __func__ << " : " << e.error_msg;
  }
}

void KafkaMgr::set_license_key(const rapidjson::Document& document) {
  try {
    TLicenseInfo _return;
    if (mapd_handler_->license_claims_.inStandardPeriod()) {
      TSessionId session;
      const auto user_name = document[K_USER_NAME].GetString();
      const auto db_name = document[K_DB_NAME].GetString();

      mapd_handler_->internal_connect(session, user_name, db_name);
      mapd_handler_->set_license_key(
          _return, session, document[K_LICENSE_KEY].GetString(), "");
    } else {
      // if license is not in valid period we simply set the license without
      // checking/validating user and return
      mapd_handler_->license_claims_.setNewClaims(document[K_LICENSE_KEY].GetString(),
                                                  mapd_handler_->base_data_path_);
      return;
    }

    if (_return.claims.size() == 0) {
      throw std::runtime_error(
          std::string("No information retrieved for the License key"));
    }
  } catch (TMapDException& e) {
    LOG(ERROR) << "HA-ERR FAILED to" << __func__ << " : " << e.error_msg;
  }
}
