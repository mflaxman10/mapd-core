#ifndef _PERSISTENT_CLIENT_H_
#define _PERSISTENT_CLIENT_H_
#include "Shared/mapd_shared_ptr.h"
#include "UltraLight.h"
#include "gen-cpp/OmniSci.h"
#include "utilities/ODBCThriftClient.h"
class PersistentClient;
template <typename FUNCTOR_TYPE>
inline void doMethodCall(PersistentClient* pC, FUNCTOR_TYPE functor);

class PersistentClient {
  template <typename FUNCTOR_TYPE>
  friend inline void doMethodCall(PersistentClient* pC, FUNCTOR_TYPE functor);

 public:
  enum class Protocol_type { binary, http };
  static std::map<std::string, ODBCThriftConnectionType> lookup;
#ifdef WIN32
  PersistentClient(const std::string& host,
                   const int port,
                   X509_STORE* x509_store,
                   bool allow_anonymous_server,
                   const ODBCThriftConnectionType protocolType,
                   ILogger* logger,
                   int connection_timeout);
#else
  PersistentClient(const std::string& host,
                   const int port,
                   const std::string& ca_name,
                   bool allow_anonymous_server,
                   const ODBCThriftConnectionType protocolType,
                   ILogger* logger,
                   int connection_timeout);
#endif

  void connect(const std::string& user,
               const std::string& passwd,
               const std::string& dbname);

  void disconnect();
  void sql_validate(TRowDescriptor& _return, const std::string& query);
  void sql_execute(TQueryResult& _return,
                   const std::string& query,
                   const bool column_format,
                   const std::string& nonce,
                   const int32_t first_n);
  void get_tables(std::vector<std::string>& _return);
  void get_users(std::vector<std::string>& _return);
  void get_roles(std::vector<std::string>& _return);
  void get_table_details(TTableDetails& _return, const std::string& table_name);
  void get_version(std::string& _return);
  void get_db_object_privs(std::vector<TDBObject>& tbo, const std::string& objectName);
  void get_db_objects_for_grantee(std::vector<TDBObject>& tbo,
                                  const std::string& roleName);

  void get_server_status(TServerStatus& _return);

  void load_table_binary_columnar(const std::string& table_name,
                                  const std::vector<TColumn>& cols);

  void get_license_claims(TLicenseInfo& license_info, const std::string& nonce);
  mapd::shared_ptr<apache::thrift::transport::TTransport> m_transport;
  mapd::shared_ptr<OmniSciClient> m_mapd_client;

 private:
  TSessionId m_sessionId;
  mapd::shared_ptr<apache::thrift::protocol::TProtocol> m_protocol;
  std::string m_user;
  std::string m_passwd;
  std::string m_dbname;
  std::string m_server;
  unsigned int m_port;
#ifdef WIN32
  const X509_STORE* m_x509_store = nullptr;
#else
  const std::string m_ca_name;
#endif
  ODBCThriftConnectionType m_protocol_type;
  bool m_allow_anonymous_server = false;
  ILogger* m_log;
  void connect();
  void set_connection();
  mapd::shared_ptr<ODBCThriftClientConnection> m_thrift_client_connection;
};

#endif
