#ifndef _MAPD_PERSISTENT_CLIENT_H_
#define _MAPD_PERSISTENT_CLIENT_H_
#include "UltraLight.h"
#include "gen-cpp/MapD.h"

class MapDPersistentClient : virtual public MapDClient {
 public:
  typedef MapDClient super;
  MapDPersistentClient(boost::shared_ptr<apache::thrift::protocol::TProtocol> protocol);
  void connect(TSessionId& _return,
               const std::string& user,
               const std::string& passwd,
               const std::string& dbname);
  void disconnect(const TSessionId& session);
  void sql_execute(TQueryResult& _return,
                   const TSessionId& session,
                   const std::string& query,
                   const bool column_format,
                   const std::string& nonce,
                   const int32_t first_n);
  void get_tables(std::vector<std::string>& _return, const TSessionId& session);
  void get_users(std::vector<std::string>& _return, const TSessionId& session);
  void get_roles(std::vector<std::string>& _return, const TSessionId& session);
  void get_table_details(TTableDetails& _return,
                         const TSessionId& session,
                         const std::string& table_name);
  void get_version(std::string& _return);
  void get_db_object_privs(std::vector<TDBObject>& tbo,
                           const TSessionId& session,
                           const std::string& objectName);
  void get_db_objects_for_grantee(std::vector<TDBObject>& tbo,
                                  const TSessionId& session,
                                  const std::string& roleName);
  void load_table_binary_columnar(const TSessionId& session,
                                  const std::string& table_name,
                                  const std::vector<TColumn>& cols);
  boost::shared_ptr<apache::thrift::transport::TTransport> m_transport;

 private:
  TSessionId m_sessionId;
  boost::shared_ptr<apache::thrift::protocol::TProtocol> m_protocol;
  std::string m_user;
  std::string m_passwd;
  std::string m_dbname;
  std::string host;
  int port;
};

class MapDThriftInit {
 public:
  enum class Protocol_type { binary, http };
  static std::map<std::string, Protocol_type> lookup;

  MapDThriftInit(boost::shared_ptr<MapDPersistentClient>& client,
                 const std::string& host,
                 const int port,
                 const std::string& server_certificate_file,
                 const Protocol_type protocol_type,
                 ILogger* log);
};
#endif
