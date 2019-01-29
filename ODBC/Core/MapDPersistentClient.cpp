#include "MapDPersistentClient.h"
#include <thrift/Thrift.h>
#include <sstream>
#include "UltraLight.h"
#include "gen-cpp/MapD.h"

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/protocol/TJSONProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TSocket.h>
#include "Shared/ThriftClient.h"

using namespace Simba;
using namespace UltraLight;
using namespace ::apache::thrift;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

/*
 * Notes on reconnecting(BE-3074). Clients may call the driver via other
 * 3rd party products such as Tableau server. In the original 'reconnection'
 * code the pgm attempted to reconnect at the application level; however
 * for a server restart it acomplete reconnection, from the socket level
 * up is required.
 *
 * Such a reconnection will also change cause the TSessionID (session number).
 * The new session id needs to be updated in the calling program and const
 * has been removed for that param.  Despite this change, testing demonstrated
 * that the calling application attempted to reuse the old session number
 * resulting * in an error being thrown.  To prevent this happing the code will
 * now retry the connection for a broader range of errors.
 *
 */

boost::shared_ptr<TTransport> get_transport(
    MapDPersistentClient::Protocol_type protocol_type,
    std::string& host,
    int port,
    std::string& server_certificate_file) {
  boost::shared_ptr<TTransport> transport;
  if (protocol_type == MapDPersistentClient::Protocol_type::binary) {
    transport = openBufferedClientTransport(host, port, server_certificate_file);
  } else {
    transport = openHttpClientTransport(host, port, server_certificate_file, true, true);
  }
  transport->open();
  return transport;
}

boost::shared_ptr<TProtocol> get_protocol(
    MapDPersistentClient::Protocol_type protocol_type,
    boost::shared_ptr<TTransport> transport) {
  boost::shared_ptr<TProtocol> protocol;
  if (protocol_type == MapDPersistentClient::Protocol_type::binary) {
    protocol.reset(new TBinaryProtocol(transport));
  } else {
    protocol.reset(new TJSONProtocol(transport));
  }
  return protocol;
}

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
  set_connection();
}

void MapDPersistentClient::connect(TSessionId& _return,
                                   const std::string& user,
                                   const std::string& passwd,
                                   const std::string& dbname) {
  m_sessionId = _return;
  m_user = user;
  m_passwd = passwd;
  m_dbname = dbname;

  try {
    m_mapd_client->connect(_return, user, passwd, dbname);
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMOmniSciException", e.error_msg);
  } catch (TException& te) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMThriftException", te.what());
  }
}

void MapDPersistentClient::set_connection() {
  std::stringstream e_stream;
  try {
    boost::shared_ptr<TTransport> transport =
        get_transport(m_protocol_type, m_server, m_port, m_server_certificate_file);
    boost::shared_ptr<TProtocol> protocol = get_protocol(m_protocol_type, transport);
    m_mapd_client = boost::shared_ptr<MapDClient>(new MapDClient(protocol));
  } catch (TMapDException& e) {
    e_stream << "host[" << m_server << "] port [" << m_port << "]"
             << "Error Reason(" << e.what() << ")";
    m_log->LogDebug("",
                    __FILE__,
                    std::to_string(__LINE__).c_str(),
                    "OmniSci Exception %s",
                    e_stream.str().c_str());
    ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e_stream.str().c_str());
  } catch (TException& te) {
    e_stream << "host[" << m_server << "] port[" << m_port << "]"
             << " Reason(" << te.what() << ")";
    m_log->LogDebug("",
                    __FILE__,
                    std::to_string(__LINE__).c_str(),
                    "Thrift exception %s",
                    e_stream.str().c_str());
    ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", e_stream.str().c_str());
  }
}
void MapDPersistentClient::disconnect(TSessionId& session) {
  try {
    m_mapd_client->disconnect(session);

    // m_transport->close();
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMOmniSciException", e.error_msg);
  } catch (TException& te) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"OMThriftException", te.what());
  }
}
void MapDPersistentClient::load_table_binary_columnar(TSessionId& session,
                                                      const std::string& table_name,
                                                      const std::vector<TColumn>& cols) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->load_table_binary_columnar(session, table_name, cols);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(m_sessionId, m_user, m_passwd, m_dbname);
        m_mapd_client->load_table_binary_columnar(session, table_name, cols);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    }
  }
}

void MapDPersistentClient::sql_execute(TQueryResult& _return,
                                       TSessionId& session,
                                       const std::string& query,
                                       const bool column_format,
                                       const std::string& nonce,
                                       const int32_t first_n) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->sql_execute(
            _return, session, query, column_format, nonce, first_n, -1);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->sql_execute(
            _return, session, query, column_format, nonce, first_n, -1);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_tables(std::vector<std::string>& _return,
                                      TSessionId& session) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_tables(_return, session);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_tables(_return, session);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_users(std::vector<std::string>& _return,
                                     TSessionId& session) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_users(_return, session);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_users(_return, session);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_roles(std::vector<std::string>& _return,
                                     TSessionId& session) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_roles(_return, session);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_roles(_return, session);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_table_details(TTableDetails& _return,
                                             TSessionId& session,
                                             const std::string& table_name) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_table_details(_return, session, table_name);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_table_details(_return, session, table_name);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    }
  }
}
void MapDPersistentClient::get_version(TSessionId& session, std::string& _return) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_version(_return);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_version(_return);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    }
  }
}

void MapDPersistentClient::get_db_object_privs(std::vector<TDBObject>& tbo,
                                               TSessionId& session,
                                               const std::string& objectName) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_db_object_privs(
            tbo, session, objectName, TDBObjectType::TableDBObjectType);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_db_object_privs(
            tbo, session, objectName, TDBObjectType::TableDBObjectType);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    }
  }
}
void MapDPersistentClient::get_db_objects_for_grantee(std::vector<TDBObject>& tbo,
                                                      TSessionId& session,
                                                      const std::string& roleName) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        m_mapd_client->get_db_objects_for_grantee(tbo, session, roleName);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException) {
        continue;
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    } else {
      try {
        set_connection();
        m_mapd_client->connect(session, m_user, m_passwd, m_dbname);
        m_mapd_client->get_db_objects_for_grantee(tbo, session, roleName);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMOmniSciException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"OMThriftException", te.what());
      }
    }
  }
}
void MapDPersistentClient::get_server_status(TServerStatus& _return,
                                             TSessionId& session) {
  m_mapd_client->get_server_status(_return, session);
}
