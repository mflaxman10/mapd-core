#include "MapDPersistentClient.h"

#include <sstream>

#include <thrift/Thrift.h>
#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/protocol/TJSONProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TSocket.h>

#include "Communication_method.h"
#include "Shared/ThriftClient.h"
#include "UltraLight.h"
#include "gen-cpp/MapD.h"

using namespace Simba;
using namespace UltraLight;
using namespace ::apache::thrift;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

/*
 * get_transport and get_protocol are simple utilies to initialize
 * the underlying Thrift objects used in the connection.
 */

mapd::shared_ptr<TTransport> get_transport(
    MapDPersistentClient::Protocol_type protocol_type,
    std::string& host,
    int port,
    std::string& server_certificate_file,
    mapd::shared_ptr<ThriftClientConnection> connMgr) {
  mapd::shared_ptr<TTransport> transport;
  if (protocol_type == MapDPersistentClient::Protocol_type::binary) {
    transport =
        connMgr->open_buffered_client_transport(host, port, server_certificate_file);
  } else {
    // The last two params are bools - use_https and  skip_verify
    // note skip_verify is to verify the server cert in the TLS handshake
    transport = connMgr->open_http_client_transport(
        host, port, server_certificate_file, !server_certificate_file.empty(), true);
  }
  transport->open();
  return transport;
}

mapd::shared_ptr<TProtocol> get_protocol(
    MapDPersistentClient::Protocol_type protocol_type,
    mapd::shared_ptr<TTransport> transport) {
  mapd::shared_ptr<TProtocol> protocol;
  if (protocol_type == MapDPersistentClient::Protocol_type::binary) {
    protocol.reset(new TBinaryProtocol(transport));
  } else {
    protocol.reset(new TJSONProtocol(transport));
  }
  return protocol;
}

/*
 * Notes on reconnecting(BE-3074). Clients may call the driver via other
 * 3rd party products such as Tableau server. In the original 'reconnection'
 * code the pgm attempted to reconnect at the application level; however
 * for a server restart a complete reconnection, from the socket level
 * up is required.
 *
 * Such a reconnection will also change the TSessionID (session number).
 * The new session id needs to be updated; previously the  calling programs
 * kept a copy of the session id and it was passed in and out via a parameter.
 * This led to unnecessary copies spread through the code base.  With change
 * BE-3136 the session id has been encapsulated within this class.
 *
 */
std::map<std::string, MapDPersistentClient::Protocol_type> MapDPersistentClient::lookup{
    {std::string("binary"), Protocol_type::binary},
    {std::string("http"), Protocol_type::http}};

MapDPersistentClient::MapDPersistentClient(const std::string& server,
                                           const int port,
                                           const std::string& server_certificate_file,
                                           const Protocol_type protocol_type,
                                           ILogger* logger)
    : m_server(server)
    , m_port(port)
    , m_server_certificate_file(server_certificate_file)
    , m_protocol_type(protocol_type)
    , m_log(logger) {
  connMgr_ = mapd::make_shared<ThriftClientConnection>();
  set_connection();
}

/*
 * Public connect method called from ULConnection
 */
void MapDPersistentClient::connect(const std::string& user,
                                   const std::string& passwd,
                                   const std::string& dbname) {
  m_user = user;
  m_passwd = passwd;
  m_dbname = dbname;
  connect();
}
/*
 * Private connect method that can be used  during a reconnection process,
 * when the the user details are known.
 */
void MapDPersistentClient::connect() {
  try {
    m_mapd_client->connect(m_sessionId, m_user, m_passwd, m_dbname);
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMConnectionError", w_converter(e.error_msg));
  } catch (TException& te) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMThriftException", w_converter(te.what()));
  }
}

/*
 * set_connection establishes the underlying thrift requirements for a
 * connection 'stitching' them together into a connection.  It doesn't
 * do the connection at the application level
 *
 */
void MapDPersistentClient::set_connection() {
  std::stringstream e_stream;
  try {
    mapd::shared_ptr<TTransport> transport = get_transport(
        m_protocol_type, m_server, m_port, m_server_certificate_file, connMgr_);
    mapd::shared_ptr<TProtocol> protocol = get_protocol(m_protocol_type, transport);
    m_mapd_client = mapd::shared_ptr<MapDClient>(new MapDClient(protocol));
  } catch (TMapDException& e) {
    e_stream << "host[" << m_server << "] port [" << m_port << "]"
             << "Error Reason(" << e.what() << ")";
    ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", w_converter(e_stream.str()));
  } catch (TException& te) {
    e_stream << "host[" << m_server << "] port[" << m_port << "]"
             << " Reason(" << te.what() << ")";
    ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", w_converter(e_stream.str()));
  }
}
void MapDPersistentClient::disconnect() {
  try {
    m_mapd_client->disconnect(m_sessionId);

    // m_transport->close();
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMOmniSciException", w_converter(e.error_msg));
  } catch (TException& te) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMThriftException", w_converter(te.what()));
  }
}

/*
 * Note on design.  Rather than push the doMethodCall function out in the
 * calling code and potential removed the following methods, I opted to
 * keep these 'stubs' which were already present as it makes debugging
 * simpler and limits the scope of the change
 */
void MapDPersistentClient::load_table_binary_columnar(const std::string& _return,
                                                      const std::vector<TColumn>& cols) {
  doMethodCall(this, [this, &_return, cols]() {
    m_mapd_client->load_table_binary_columnar(m_sessionId, _return, cols);
  });
}

void MapDPersistentClient::sql_execute(TQueryResult& _return,
                                       const std::string& query,
                                       const bool column_format,
                                       const std::string& nonce,
                                       const int32_t first_n) {
  //-1  in call for at_most_n;
  doMethodCall(this, [this, &_return, query, column_format, nonce, first_n]() {
    m_mapd_client->sql_execute(
        _return, m_sessionId, query, column_format, nonce, first_n, -1);
  });
}
void MapDPersistentClient::get_tables(std::vector<std::string>& _return) {
  doMethodCall(this,
               [this, &_return]() { m_mapd_client->get_tables(_return, m_sessionId); });
}
void MapDPersistentClient::get_users(std::vector<std::string>& _return) {
  doMethodCall(this,
               [this, &_return]() { m_mapd_client->get_users(_return, m_sessionId); });
}
void MapDPersistentClient::get_roles(std::vector<std::string>& _return) {
  doMethodCall(this,
               [this, &_return]() { m_mapd_client->get_roles(_return, m_sessionId); });
}
void MapDPersistentClient::get_table_details(TTableDetails& _return,
                                             const std::string& table_name) {
  doMethodCall(this, [this, &_return, &table_name]() {
    m_mapd_client->get_table_details(_return, m_sessionId, table_name);
  });
}
void MapDPersistentClient::get_version(std::string& _return) {
  doMethodCall(this, [this, &_return]() { m_mapd_client->get_version(_return); });
}
void MapDPersistentClient::get_db_object_privs(std::vector<TDBObject>& _return,
                                               const std::string& objectName) {
  // TODO object type should become a param
  doMethodCall(this, [this, &_return, objectName]() {
    m_mapd_client->get_db_object_privs(
        _return, m_sessionId, objectName, TDBObjectType::TableDBObjectType);
  });
}
void MapDPersistentClient::get_db_objects_for_grantee(std::vector<TDBObject>& _return,
                                                      const std::string& roleName) {
  doMethodCall(this, [this, &_return, roleName]() {
    m_mapd_client->get_db_objects_for_grantee(_return, m_sessionId, roleName);
  });
}
void MapDPersistentClient::get_server_status(TServerStatus& _return) {
  doMethodCall(this, [this, &_return]() {
    m_mapd_client->get_server_status(_return, m_sessionId);
  });
}
void MapDPersistentClient::get_license_claims(TLicenseInfo& _return,
                                              const std::string& nonce) {
  doMethodCall(this, [this, &_return, nonce]() {
    m_mapd_client->get_license_claims(_return, m_sessionId, nonce);
  });
}
