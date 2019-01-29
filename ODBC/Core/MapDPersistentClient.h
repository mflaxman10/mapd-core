#ifndef _MAPD_PERSISTENT_CLIENT_H_
#define _MAPD_PERSISTENT_CLIENT_H_
#include "UltraLight.h"
#include "gen-cpp/MapD.h"

class MapDPersistentClient {
 public:
  enum class Protocol_type { binary, http };
  static std::map<std::string, Protocol_type> lookup;
  const static unsigned int MAX_CONNECTION_RETRY = 5;

  MapDPersistentClient(const std::string& host,
                       const int port,
                       const std::string& server_certificate_file,
                       const Protocol_type protocolType,
                       ILogger* logger);

  void connect(TSessionId& _return,
               const std::string& user,
               const std::string& passwd,
               const std::string& dbname);

  void disconnect(TSessionId& session);
  void sql_execute(TQueryResult& _return,
                   TSessionId& session,
                   const std::string& query,
                   const bool column_format,
                   const std::string& nonce,
                   const int32_t first_n);
  void get_tables(std::vector<std::string>& _return, TSessionId& session);
  void get_users(std::vector<std::string>& _return, TSessionId& session);
  void get_roles(std::vector<std::string>& _return, TSessionId& session);
  void get_table_details(TTableDetails& _return,
                         TSessionId& session,
                         const std::string& table_name);
  // get_version doesn't need session.  However if the connection
  // fails the underlying code will attempt to reconnect and get a new
  // session number.
  void get_version(TSessionId& session, std::string& _return);
  void get_db_object_privs(std::vector<TDBObject>& tbo,
                           TSessionId& session,
                           const std::string& objectName);
  void get_db_objects_for_grantee(std::vector<TDBObject>& tbo,
                                  TSessionId& session,
                                  const std::string& roleName);

  void get_server_status(TServerStatus& _return, TSessionId& session);

  void load_table_binary_columnar(TSessionId& session,
                                  const std::string& table_name,
                                  const std::vector<TColumn>& cols);

  boost::shared_ptr<apache::thrift::transport::TTransport> m_transport;
  boost::shared_ptr<MapDClient> m_mapd_client;

 private:
  TSessionId m_sessionId;
  boost::shared_ptr<apache::thrift::protocol::TProtocol> m_protocol;
  std::string m_user;
  std::string m_passwd;
  std::string m_dbname;
  std::string m_server;
  int m_port;
  std::string m_server_certificate_file;
  Protocol_type m_protocol_type;
  ILogger* m_log;
  void set_connection();
};

#endif
