#include "MapDPersistentClient.h"
#include <thrift/Thrift.h>
#include "UltraLight.h"
#include "gen-cpp/MapD.h"

#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/transport/TBufferTransports.h>
#include <thrift/transport/TSocket.h>

using namespace Simba;
using namespace UltraLight;
using namespace ::apache::thrift;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

MapDPersistentClient::MapDPersistentClient(
    boost::shared_ptr<apache::thrift::protocol::TProtocol> protocol)
    : super(protocol) {
  ;  // Nothing from base to elaborate at present.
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
    super::connect(_return, user, passwd, dbname);
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"MDMapDException", e.error_msg);
  } catch (TException& te) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"MDThriftException", te.what());
  }
}

void MapDPersistentClient::disconnect(const TSessionId& session) {
  try {
    super::disconnect(session);
    m_transport->close();
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"MDMapDException", e.error_msg);
  } catch (TException& te) {
    ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"MDThriftException", te.what());
  }
}
void MapDPersistentClient::load_table_binary_columnar(const TSessionId& session,
                                                      const std::string& table_name,
                                                      const std::vector<TColumn>& cols) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::load_table_binary_columnar(session, table_name, cols);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::load_table_binary_columnar(session, table_name, cols);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    }
  }
}

void MapDPersistentClient::sql_execute(TQueryResult& _return,
                                       const TSessionId& session,
                                       const std::string& query,
                                       const bool column_format,
                                       const std::string& nonce,
                                       const int32_t first_n) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::sql_execute(_return, session, query, column_format, nonce, first_n, -1);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::sql_execute(_return, session, query, column_format, nonce, first_n, -1);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    }
  }
#if 0
  std::cout << "\nsql_execute query " << query << "\n";
  std::cout << "\trow num col descriptions returned " << _return.row_set.row_desc.size() << "\n";
  for(unsigned int i = 0; i < _return.row_set.row_desc.size(); ++i) {
    std::cout << "col name    [" << _return.row_set.row_desc[i].col_name << "]\n";
    std::cout << "col_type" << _return.row_set.row_desc[i].col_type << "\n";
    std::cout << "source name [" << _return.row_set.row_desc[i].src_name << "]\n";
  }
  std::cout << "\tsql_execute rows returned " << _return.row_set.rows.size() << "\n";
  if (_return.row_set.rows.size() > 0)
    std::cout << "\t\tsql_execute cols with rows " << _return.row_set.rows[0].cols.size() << "\n";
  for(unsigned int i = 0; i < _return.row_set.rows.size(); ++i) {
    for(unsigned int j = 0; j < _return.row_set.rows[i].cols.size(); ++j) {
      std::cout << "" << _return.row_set.rows[i].cols[j].val.int_val << ":";
    }
    std::cout << "\n";
  }
#endif
}

void MapDPersistentClient::get_tables(std::vector<std::string>& _return,
                                      const TSessionId& session) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_tables(_return, session);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_tables(_return, session);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_users(std::vector<std::string>& _return,
                                     const TSessionId& session) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_users(_return, session);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_users(_return, session);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_roles(std::vector<std::string>& _return,
                                     const TSessionId& session) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_roles(_return, session);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_roles(_return, session);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
      break;
    }
  }
}

void MapDPersistentClient::get_table_details(TTableDetails& _return,
                                             const TSessionId& session,
                                             const std::string& table_name) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_table_details(_return, session, table_name);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_table_details(_return, session, table_name);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    }
  }
}
void MapDPersistentClient::get_version(std::string& _return) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_version(_return);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_version(_return);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    }
  }
}

void MapDPersistentClient::get_db_object_privs(std::vector<TDBObject>& tbo,
                                               const TSessionId& session,
                                               const std::string& objectName) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_db_object_privs(
            tbo, session, objectName, TDBObjectType::TableDBObjectType);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_db_object_privs(
            tbo, session, objectName, TDBObjectType::TableDBObjectType);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    }
  }
}
void MapDPersistentClient::get_db_objects_for_grantee(std::vector<TDBObject>& tbo,
                                                      const TSessionId& session,
                                                      const std::string& roleName) {
  for (int i = 0; i < 2; i++) {
    if (i < 1) {
      try {
        super::get_db_objects_for_grantee(tbo, session, roleName);
        break;
      } catch (TTransportException) {
        continue;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    } else {
      try {
        super::connect(m_sessionId, m_user, m_passwd, m_dbname);
        super::get_db_objects_for_grantee(tbo, session, roleName);
        break;
      } catch (TMapDException& e) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
      } catch (TException& te) {
        ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
      }
    }
  }
}
MapDThriftInit::MapDThriftInit(boost::shared_ptr<MapDPersistentClient>& client,
                               std::string username,
                               std::string passwd,
                               std::string host,
                               int port) {
  boost::shared_ptr<TSocket> socket;
  boost::shared_ptr<TTransport> transport;
  boost::shared_ptr<TProtocol> protocol;

  try {
    socket.reset(new TSocket(host, port));
    transport.reset(new TBufferedTransport(socket));
    protocol.reset(new TBinaryProtocol(transport));
    client = boost::shared_ptr<MapDPersistentClient>(new MapDPersistentClient(protocol));
    transport->open();
    client->m_transport = transport;
  } catch (TMapDException& e) {
    ULTHROW1(DIAG_GENERAL_ERROR, L"MDMapDException", e.error_msg);
  } catch (TException& te) {
    ULTHROW1(DIAG_GENERAL_ERROR, L"MDThriftException", te.what());
  }
}
