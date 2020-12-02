// =================================================================================================
///  @file ULConnection.cpp
///
///  UltraLight DSIConnection implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

// Prevents Windows warning about min/max name conflicts with std::
#define NOMINMAX
#include "ULConnection.h"
#include "PersistentClient.h"
#undef BOOST_HAS_PRAGMA_DETECT_MISMATCH
#include <openssl/bio.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

#include <rapidjson/document.h>
#include <boost/algorithm/string.hpp>
#include <boost/numeric/conversion/cast.hpp>
#include <regex>
#include <sstream>
#include <string>
#include <vector>
#include "IDriver.h"
#include "IEnvironment.h"
#include "ILogger.h"
#include "ULStatement.h"
#ifdef WIN32
#include "utilities/mgr_x509_store.h"
#endif
#if !defined(SERVERTARGET) && (defined(WIN32) || defined(_WIN64))
#include "ULConnectionDialog.h"
#endif

#include <array>
#include <iostream>
#include <random>
#include "Shared/base64.h"
#include "cpp_jwt/ec_processor.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;

#include <algorithm>

int string_to_numeric(const std::string& port) {
  try {
    return std::stoi(port);
  } catch (std::out_of_range) {
    std::stringstream err_msg;
    err_msg << "Value [" << port << "]";
    ULTHROW1(DIAG_INVALID_AUTH_SPEC,
             L"OMValueTooLargerForConversion",
             w_converter(err_msg.str()));
  }
}

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULConnection::ULConnection(IEnvironment* in_environment)
    : DSIConnection(in_environment), m_log(in_environment->GetLog()) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULConnection", "ULConnection");
  SetConnectionPropertyValues();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULConnection::~ULConnection() {
  ;
}

ODBCThriftConnectionType ULConnection::set_protocol(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  // Default to binary
  std::string proto =
      GetOptionalSettingOrDefault(UL_PROTOCOL_KEY, in_connectionSettings, L"binary")
          .GetStringValue();
  // make it all lower case.
  boost::algorithm::to_lower(proto);

  auto iter = PersistentClient::lookup.find(proto);

  if (iter == PersistentClient::lookup.end()) {
    // For an invalid specification grab out all possible options
    // to augment the error message.
    std::string possible_protocols;
    for (auto x : PersistentClient::lookup) {
      // Inefficient use of strings - but will only happen on error path.
      if (!possible_protocols.empty())
        possible_protocols += ":";
      possible_protocols += x.first;
    }
    std::stringstream err_msg;
    err_msg << "[" << proto << "]. Possible values are [" << possible_protocols << "]";
    ULTHROW1(DIAG_INVALID_AUTH_SPEC, L"OMInvalidProtocol", w_converter(err_msg.str()));
  }
  return (*iter).second;
}

int ULConnection::set_max_rows(const DSIConnSettingRequestMap& in_connectionSettings) {
  std::string maxRowsStr =
      GetOptionalSettingOrDefault(UL_MAX_ROWS_KEY, in_connectionSettings, L"-1")
          .GetStringValue();
  // match signed number
  std::regex signed_integer_regex("(^[+-]?\\d{1,}$)");
  if (!std::regex_search(maxRowsStr, signed_integer_regex)) {
    std::stringstream err_msg;
    err_msg << "Value [" << maxRowsStr << "]";
    ULTHROW1(DIAG_INVALID_AUTH_SPEC, L"OMMaxRowsNotNumeric", w_converter(err_msg.str()));
  }

  int maxRows = string_to_numeric(maxRowsStr);
  if (maxRows == 0)
    maxRows = 10000;
  else if (maxRows < 0)
    maxRows = -1;
  return maxRows;
}
unsigned int ULConnection::validate_unsigned_numeric(const std::string& numeric_string,
                                                     const std::string& field_name) {
  size_t err_pos;
  if ((err_pos = numeric_string.find_first_not_of("0123456789")) != std::string::npos) {
    std::stringstream err_msg;
    err_msg << "Found " << numeric_string[err_pos] << " at index " << err_pos << " from ["
            << numeric_string << "] field " << field_name;
    ULTHROW1(DIAG_INVALID_AUTH_SPEC, L"OMNotNumeric", w_converter(err_msg.str()));
  }
  return (unsigned int)string_to_numeric(numeric_string);
}

unsigned int ULConnection::set_port(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  // Port is optional as it can be supplied in the host string
  std::string port = GetOptionalSettingOrDefault(UL_PORT_KEY, in_connectionSettings, L"0")
                         .GetStringValue();
  return validate_unsigned_numeric(port, "port");
}

unsigned int ULConnection::set_connection_timeout(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  // Port is optional as it can be supplied in the host string
  std::string timeout =
      GetOptionalSettingOrDefault(UL_CONNECTION_TIMEOUT_KEY, in_connectionSettings, L"0")
          .GetStringValue();
  if (timeout.empty()) {
    timeout = "0";
  }
  unsigned int timeout_sec = validate_unsigned_numeric(timeout, "connection timeout");
  return timeout_sec * 1000;  // convert to ms
}

std::pair<std::string, unsigned int> ULConnection::set_server_name() {
  std::string host =
      GetOptionalSettingOrDefault(UL_HOST_KEY, m_connectionSettingsMap, L"")
          .GetStringValue();
  std::string server =
      GetOptionalSettingOrDefault(UL_SERVER_KEY, m_connectionSettingsMap, L"")
          .GetStringValue();
  if (server.empty() && host.empty()) {
    ULTHROW(DIAG_INVALID_AUTH_SPEC, L"OMNoServerHost");
  }
  if (!server.empty() && !host.empty()) {
    ULTHROW(DIAG_INVALID_AUTH_SPEC, L"OMBothServerHost");
  }
  if (host.empty())
    host = server;

  std::vector<std::string> hostPortPair;
  boost::algorithm::split(hostPortPair, host, boost::algorithm::is_any_of(":"));
  if (hostPortPair.size() > 2)
    ULTHROW1(DIAG_INVALID_AUTH_SPEC, L"OMTooManyHostValues", w_converter(host));

  if (1 == hostPortPair.size())
    return std::pair<std::string, unsigned int>(hostPortPair[0], 0);

  return std::pair<std::string, unsigned int>(
      hostPortPair[0], validate_unsigned_numeric(hostPortPair[1], "port"));
}

unsigned int ULConnection::arbitrate_port_numbers(unsigned int source_port,
                                                  unsigned int host_port) {
  if (source_port == 0 && host_port == 0)
    ULTHROW(DIAG_INVALID_AUTH_SPEC, L"OMNotPortSupplied");
  // if two supplied and different
  if (source_port != 0 && host_port != 0 && source_port != host_port)
    ULTHROW2(DIAG_INVALID_AUTH_SPEC,
             L"OMTooManyPortSupplied",
             std::to_wstring(source_port).c_str(),
             std::to_wstring(host_port).c_str());
  if (host_port == 0)
    host_port = source_port;
  return host_port;
}

bool ULConnection::getAllowAnonynousInd() {
  std::string value =
      GetOptionalSettingOrDefault(UL_ALLOW_ANONYMOUS_SERVER, m_connectionSettingsMap, L"")
          .GetStringValue();
  boost::algorithm::to_lower(value);
  return value == "true";
}
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::Connect(const DSIConnSettingRequestMap& in_connectionSettings) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULConnection", "Connect");
  set_text_escape_option(in_connectionSettings);
  set_remove_empty_schema(in_connectionSettings);
  set_lf_escape_option(in_connectionSettings);
  set_sqlprepare(in_connectionSettings);

  // The SimbaEngine SDK will call UpdateConnectionSettings() prior to calling
  // this
  // function. This will ensure that all valid keys required to create a
  // connection have
  // been specified and are stored within in_connectionSettings. When this
  // function has
  // has been called, all of the required keys that were marked in
  // UpdateConnectionSettings() are present in in_connectionSettings map, while
  // the
  // optional keys may or may not be present. Use
  // GetRequiredSetting()/GetOptionalSetting() to easily access key values in
  // the map.
  //
  // This method should validate each of the incoming values and throw an error
  // in the
  // event of an invalid value.

  // Store the DSN settings for use later, such as in retrieving the DSN that
  // has been
  // connected to, if one has been used.
  m_connectionSettingsMap = in_connectionSettings;

  std::pair<std::string, unsigned int> host_and_port = set_server_name();
  m_server = host_and_port.first;
  m_port = arbitrate_port_numbers(set_port(in_connectionSettings), host_and_port.second);
  m_connection_timeout = set_connection_timeout(in_connectionSettings);
  m_database =
      GetRequiredSetting(UL_DATABASE_KEY, m_connectionSettingsMap).GetStringValue();
  m_pwd = GetRequiredSetting(UL_PWD_KEY, m_connectionSettingsMap).GetStringValue();
  m_uid = GetRequiredSetting(UL_UID_KEY, m_connectionSettingsMap).GetStringValue();
  m_maxRows = set_max_rows(in_connectionSettings);

  auto protocol = set_protocol(in_connectionSettings);
  bool allow_anonymous_server = getAllowAnonynousInd();
#ifdef WIN32
  X509_STORE_ptr x509_store = windows_cert_reader();
  m_client.reset(new PersistentClient(m_server,
                                      m_port,
                                      x509_store.get(),
                                      allow_anonymous_server,
                                      protocol,
                                      m_log,
                                      m_connection_timeout));
#else
  std::string ca =
      GetOptionalSettingOrDefault(UL_SERVER_CA_CERT_KEY, m_connectionSettingsMap, L"")
          .GetStringValue();
  m_client.reset(new PersistentClient(m_server,
                                      m_port,
                                      ca,
                                      allow_anonymous_server,
                                      protocol,
                                      m_log,
                                      m_connection_timeout));
#endif

  m_client->connect(m_uid, m_pwd, m_database);
  if (!validate_ee_connection()) {
    Disconnect();
    ULTHROW(DIAG_INVALID_AUTH_SPEC, L"OMInvalidLicense");
  }
  simba_string version;
  m_client->get_version(version);
  set_properties(version);
  is_connected_ = true;
}

void ULConnection::set_properties(const simba_string& version) {
  SetProperty(DSI_CONN_DBMS_VER,
              AttributeData::MakeNewWStringAttributeData(simba_wstring(version)));
  SetProperty(DSI_CONN_DRIVER_VER,
              AttributeData::MakeNewWStringAttributeData(OMNISCI_ODBC_VERSION));

  // SetProperty(DSI_CONN_CATALOG_NAME,
  // AttributeData::MakeNewWStringAttributeData("N"));
  //	SetProperty(DSI_CONN_CATALOG_NAME_SEPARATOR,
  // AttributeData::MakeNewWStringAttributeData("."));
  SetProperty(DSI_CONN_DATA_SOURCE_READ_ONLY,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_SERVER_NAME, AttributeData::MakeNewWStringAttributeData(m_server));
  SetProperty(DSI_CONN_USER_NAME, AttributeData::MakeNewWStringAttributeData(m_uid));

  //
  //  From this point, m_uid gets used as a schema for catalog functions, but
  //  schemas are
  //  not supported, only catalogs (databases), tables and columns.  Set
  //  m_uid to
  //  an empty string so it doesn't get misused.
  //
  m_uid = "";
  SetProperty(DSI_CONN_CURRENT_CATALOG,
              AttributeData::MakeNewWStringAttributeData(m_database));
  SetProperty(DSI_CONN_SPECIAL_CHARACTERS,
              AttributeData::MakeNewWStringAttributeData("$"));
  SetProperty(DSI_CONN_CATALOG_TERM,
              AttributeData::MakeNewWStringAttributeData("database"));
  SetProperty(DSI_CONN_SCHEMA_TERM, AttributeData::MakeNewWStringAttributeData(""));
  SetProperty(DSI_CONN_PROCEDURE_TERM, AttributeData::MakeNewWStringAttributeData(""));
  //	SetProperty(DSI_CONN_SEARCH_PATTERN_ESCAPE,
  // AttributeData::MakeNewWStringAttributeData(""));
  SetProperty(DSI_CONN_MULTIPLE_ACTIVE_TXN,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_DESCRIBE_PARAMETER,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_AUTO_IPD,
              AttributeData::MakeNewUInt32AttributeData(DSI_PROP_AUTO_IPD_ON));
  SetProperty(DSI_CONN_DBMS_NAME,
              AttributeData::MakeNewWStringAttributeData("MapD Core"));
  SetProperty(DSI_CONN_DRIVER_NAME,
              AttributeData::MakeNewWStringAttributeData("OmniSciDriver"));
  SetProperty(DSI_CONN_SQL92_NUMERIC_VALUE_FUNCTIONS,
              AttributeData::MakeNewUInt32AttributeData(DSI_SNVF_CHAR_LENGTH |
                                                        DSI_SNVF_CHARACTER_LENGTH |
                                                        DSI_SNVF_OCTET_LENGTH));
  SetProperty(DSI_CONN_SUPPORTED_SQL_VARCHAR_CONVERSIONS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_CVT_CHAR | DSI_CVT_VARCHAR | DSI_CVT_WCHAR | DSI_CVT_WVARCHAR));
  SetProperty(DSI_CONN_SUPPORTED_SQL_BIT_CONVERSIONS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_CVT_INTEGER | DSI_CVT_NUMERIC | DSI_CVT_DECIMAL | DSI_CVT_TINYINT |
                  DSI_CVT_SMALLINT | DSI_CVT_INTEGER | DSI_CVT_BIGINT | DSI_CVT_REAL |
                  DSI_CVT_FLOAT | DSI_CVT_DOUBLE));
  SetProperty(DSI_CONN_SUPPORTED_SQL_SMALLINT_CONVERSIONS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_CVT_BIT | DSI_CVT_NUMERIC | DSI_CVT_DECIMAL | DSI_CVT_TINYINT |
                  DSI_CVT_INTEGER | DSI_CVT_BIGINT | DSI_CVT_REAL | DSI_CVT_FLOAT |
                  DSI_CVT_DOUBLE));
  SetProperty(DSI_CONN_SUPPORTED_SQL_INTEGER_CONVERSIONS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_CVT_BIT | DSI_CVT_NUMERIC | DSI_CVT_DECIMAL | DSI_CVT_TINYINT |
                  DSI_CVT_SMALLINT | DSI_CVT_BIGINT | DSI_CVT_REAL | DSI_CVT_FLOAT |
                  DSI_CVT_DOUBLE));
  SetProperty(DSI_CONN_SUPPORTED_SQL_BIGINT_CONVERSIONS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_CVT_BIT | DSI_CVT_NUMERIC | DSI_CVT_DECIMAL | DSI_CVT_TINYINT |
                  DSI_CVT_SMALLINT | DSI_CVT_INTEGER | DSI_CVT_REAL | DSI_CVT_FLOAT |
                  DSI_CVT_DOUBLE));
  SetProperty(DSI_CONN_SUPPORTED_SQL_TIME_CONVERSIONS,
              AttributeData::MakeNewUInt32AttributeData(DSI_CVT_TIME));
  SetProperty(
      DSI_CONN_SUPPORTED_SQL_TIMESTAMP_CONVERSIONS,
      AttributeData::MakeNewUInt32AttributeData(DSI_CVT_DATE | DSI_CVT_TIMESTAMP));
  SetProperty(
      DSI_CONN_SUPPORTED_SQL_DATE_CONVERSIONS,
      AttributeData::MakeNewUInt32AttributeData(DSI_CVT_DATE | DSI_CVT_TIMESTAMP));
  SetProperty(DSI_CONN_CATALOG_LOCATION,
              AttributeData::MakeNewUInt16AttributeData(DSI_CL_START));
  SetProperty(DSI_CONN_CORRELATION_NAME, AttributeData::MakeNewUInt16AttributeData(0));

  SetProperty(DSI_CONN_CREATE_TABLE,
              AttributeData::MakeNewUInt32AttributeData(DSI_CT_CREATE_TABLE));
  SetProperty(DSI_CONN_CREATE_VIEW,
              AttributeData::MakeNewUInt32AttributeData(DSI_CV_CREATE_VIEW));
  SetProperty(DSI_CONN_SCHEMA_USAGE,
              AttributeData::MakeNewUInt32AttributeData(DSI_SU_TABLE_DEFINITION |
                                                        DSI_SU_PRIVILEGE_DEFINITION |
                                                        DSI_SU_DML_STATEMENTS));
  SetProperty(DSI_CONN_CATALOG_USAGE,
              AttributeData::MakeNewUInt32AttributeData(DSI_CU_DML_STATEMENTS |
                                                        DSI_CU_TABLE_DEFINITION));
  SetProperty(
      DSI_CONN_TIMEDATE_FUNCTIONS,
      AttributeData::MakeNewUInt32AttributeData(
          DSI_FN_TD_NOW | DSI_FN_TD_CURDATE | DSI_FN_TD_CURTIME | DSI_FN_TD_CURRENT_DATE |
          DSI_FN_TD_CURRENT_TIMESTAMP | DSI_FN_TD_DAYNAME | DSI_FN_TD_QUARTER |
          DSI_FN_TD_DAYOFMONTH | DSI_FN_TD_DAYOFWEEK | DSI_FN_TD_DAYOFYEAR |
          DSI_FN_TD_MONTH | DSI_FN_TD_WEEK | DSI_FN_TD_YEAR | DSI_FN_TD_HOUR |
          DSI_FN_TD_MINUTE | DSI_FN_TD_SECOND));
  SetProperty(DSI_CONN_TIMEDATE_ADD_INTERVALS,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_TIMEDATE_DIFF_INTERVALS,
              AttributeData::MakeNewUInt32AttributeData(0));

  SetProperty(DSI_CONN_DYNAMIC_CURSOR_ATTRIBUTES1,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_KEYSET_CURSOR_ATTRIBUTES1,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_STATIC_CURSOR_ATTRIBUTES1,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_FORWARD_ONLY_CURSOR_ATTRIBUTES1,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_KEYSET_CURSOR_ATTRIBUTES2,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_STATIC_CURSOR_ATTRIBUTES2,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_NON_NULLABLE_COLUMNS,
              AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_CONCAT_NULL_BEHAVIOR,
              AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_IDENTIFIER_CASE,
              AttributeData::MakeNewUInt16AttributeData(DSI_IC_MIXED));
  SetProperty(DSI_CONN_MAX_INDEX_SIZE, AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_MAX_ROW_SIZE, AttributeData::MakeNewUInt32AttributeData(8060));
  SetProperty(DSI_CONN_MAX_COLUMN_NAME_LEN,
              AttributeData::MakeNewUInt16AttributeData(128));
  SetProperty(DSI_CONN_MAX_ROW_SIZE_INCLUDES_LONG,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_MAX_TABLES_IN_SELECT,
              AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_NULL_COLLATION, AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_ORDER_BY_COLUMNS_IN_SELECT,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_CURSOR_COMMIT_BEHAVIOR,
              AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_CURSOR_ROLLBACK_BEHAVIOR,
              AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_QUOTED_IDENTIFIER_CASE,
              AttributeData::MakeNewUInt16AttributeData(DSI_IC_MIXED));
  SetProperty(DSI_CONN_MULT_RESULT_SETS, AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_ACCESSIBLE_PROCEDURES,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_ACCESSIBLE_TABLES,
              AttributeData::MakeNewWStringAttributeData("Y"));
  SetProperty(DSI_CONN_OUTER_JOINS, AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_OJ_CAPABILITIES,
              AttributeData::MakeNewUInt32AttributeData(DSI_OJ_LEFT | DSI_OJ_INNER));
  SetProperty(DSI_CONN_PROCEDURES, AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_LIKE_ESCAPE_CLAUSE,
              AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_MAX_COLUMNS_IN_INDEX,
              AttributeData::MakeNewUInt16AttributeData(128));
  SetProperty(DSI_CONN_MAX_COLUMNS_IN_ORDER_BY,
              AttributeData::MakeNewUInt16AttributeData(0));
  SetProperty(DSI_CONN_MAX_COLUMNS_IN_SELECT,
              AttributeData::MakeNewUInt16AttributeData(4096));
  SetProperty(DSI_CONN_MAX_COLUMNS_IN_TABLE,
              AttributeData::MakeNewUInt16AttributeData(1024));
  SetProperty(DSI_CONN_ODBC_SQL_CONFORMANCE,
              AttributeData::MakeNewInt16AttributeData(SQL_OSC_CORE));
  SetProperty(DSI_CONN_OUTER_JOINS, AttributeData::MakeNewWStringAttributeData("N"));
  SetProperty(DSI_CONN_SQL92_RELATIONAL_JOIN_OPERATORS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_SRJO_LEFT_OUTER_JOIN | DSI_SRJO_CROSS_JOIN | DSI_SRJO_INNER_JOIN));
  SetProperty(DSI_CONN_DATETIME_LITERALS,
              AttributeData::MakeNewUInt32AttributeData(
                  DSI_DL_SQL92_DATE | DSI_DL_SQL92_TIME | DSI_DL_SQL92_TIMESTAMP));
  SetProperty(DSI_CONN_STRING_FUNCTIONS,
              AttributeData::MakeNewUInt32AttributeData(DSI_FN_STR_LENGTH |
                                                        DSI_FN_STR_OCTET_LENGTH));
  SetProperty(DSI_CONN_SYSTEM_FUNCTIONS, AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_AGGREGATE_FUNCTIONS,
              AttributeData::MakeNewUInt32AttributeData(DSI_AF_ALL));

  SetProperty(DSI_CONN_MAX_CATALOG_NAME_LEN,
              AttributeData::MakeNewUInt16AttributeData(128));
  SetProperty(DSI_CONN_EXPRESSIONS_IN_ORDERBY,
              AttributeData::MakeNewWStringAttributeData("Y"));
  SetProperty(DSI_CONN_MAX_SCHEMA_NAME_LEN,
              AttributeData::MakeNewUInt16AttributeData(128));
  SetProperty(DSI_CONN_MAX_IDENTIFIER_LEN,
              AttributeData::MakeNewUInt16AttributeData(128));
  SetProperty(DSI_CONN_MAX_TABLE_NAME_LEN,
              AttributeData::MakeNewUInt16AttributeData(128));
  SetProperty(DSI_CONN_TXN_ISOLATION_OPTION,
              AttributeData::MakeNewUInt32AttributeData(0));
  SetProperty(DSI_CONN_BOOKMARK_PERSISTENCE,
              AttributeData::MakeNewUInt32AttributeData(0));
}

void ULConnection::VerifyRequiredSetting(
    const simba_wstring& in_settingName,
    const Simba::DSI::DSIConnSettingRequestMap& in_connectionSettings,
    Simba::DSI::DSIConnSettingResponseMap& out_connectionSettings,
    bool in_allowEmpty) {
  ENTRANCE_LOG(m_log, "Simba::Quickstart", "ULConnection", "VerifyRequiredSettings");
  boost::ignore_unused_variable_warning(out_connectionSettings);

  if (in_allowEmpty)
    return;  // Right now only a non-blank string is checked for.

  // Right now, the connection attributes of server, port, pwd, uid and db are
  // required,
  // so throw an exception if any are left empty.
  simba_wstring w_str =
      GetRequiredSetting(in_settingName, in_connectionSettings).GetStringValue();

  if (w_str.IsEmpty())
    ULTHROW1(DIAG_INVALID_STR_OR_BUFFER_LENGTH, L"OMEmptyConnectAttr", in_settingName);
  //	out_connectionSettings.insert(in_connectionSettings.G)
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IStatement* ULConnection::CreateStatement() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULConnection", "CreateStatement");
  return new ULStatement(this);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::Disconnect() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULConnection", "Disconnect");

  m_client->disconnect();
  is_connected_ = false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ILogger* ULConnection::GetLog() {
  // This implementation uses one log for the entire driver, however it's
  // possible to also
  // use a separate log for each connection, thus enabling better debugging of
  // multiple
  // connections at once.
  return m_log;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULConnection::PromptDialog(DSIConnSettingResponseMap& in_connResponseMap,
                                DSIConnSettingRequestMap& io_connectionSettings,
                                HWND in_parentWindow,
                                PromptType in_promptType) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULConnection", "PromptDialog");

  // Avoid compiler warnings.
  UNUSED(in_connResponseMap);

#if !defined(SERVERTARGET) && (defined(WIN32) || defined(_WIN64))

  return ULConnectionDialog::Prompt(
      io_connectionSettings, m_log, in_parentWindow, (PROMPT_REQUIRED == in_promptType));

#else

  UNUSED(in_parentWindow);
  UNUSED(in_promptType);

  io_connectionSettings[UL_UID_KEY] = Variant(simba_wstring(""));
  io_connectionSettings[UL_PWD_KEY] = Variant(simba_wstring(""));

  return false;

#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::UpdateConnectionSettings(
    const DSIConnSettingRequestMap& in_connectionSettings,
    DSIConnSettingResponseMap& out_connectionSettings) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULConnection", "UpdateConnectionSettings");

  // This function will receive all incoming connection settings as specified in
  // the DSN
  // used to establish the connection.  Use the
  // VerifyRequiredSetting()/VerifyOptionalSetting() utility functions to ensure
  // that all
  // required and optional keys are present to establish a connection. If any
  // required
  // values are missing, then the driver will fail to connect or call
  // PromptDialog(),
  // depending on the connection settings. If all required values are present,
  // then
  // Connect() will be called.
  //
  // If a key is missing from the DSN, then add it to the
  // out_connectionSettings.
  //
  // Data validation for the keys should be done in Connect()
  //
  // This driver has the following settings:
  //      Required Key: UID - represents a name of a user, could be anything.
  //      Required Key: SERVER - Host name of target
  //      Required Key: PWD - represents the password, could be anything.
  //      Required Key: DATABASE
  VerifyRequiredSetting(UL_UID_KEY, in_connectionSettings, out_connectionSettings, FALSE);
  VerifyRequiredSetting(UL_PWD_KEY, in_connectionSettings, out_connectionSettings, FALSE);
  try {
    VerifyRequiredSetting(
        UL_SERVER_KEY, in_connectionSettings, out_connectionSettings, FALSE);
  } catch (Simba::Support::ErrorException e) {
    VerifyRequiredSetting(
        UL_HOST_KEY, in_connectionSettings, out_connectionSettings, FALSE);
  }
  VerifyRequiredSetting(
      UL_PORT_KEY, in_connectionSettings, out_connectionSettings, FALSE);
  VerifyRequiredSetting(
      UL_DATABASE_KEY, in_connectionSettings, out_connectionSettings, FALSE);
}

// Private
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::DoReset() {
  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::SetConnectionPropertyValues() {}

void ULConnection::set_text_escape_option(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  std::string text_escape =
      GetOptionalSettingOrDefault(
          UL_ALLOW_QUOTE_TEXT_ESCAPE, in_connectionSettings, L"false")
          .GetStringValue();
  quote_escape_on_insert_text_ = (text_escape == "false") ? false : true;
}

void ULConnection::set_lf_escape_option(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  std::string lf_escape = GetOptionalSettingOrDefault(
                              UL_ALLOW_LF_TEXT_ESCAPE, in_connectionSettings, L"false")
                              .GetStringValue();
  lf_escape_on_insert_text_ = (lf_escape == "false") ? false : true;
}

void ULConnection::set_remove_empty_schema(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  std::string remove_empty_schema =
      GetOptionalSettingOrDefault(
          UL_REMOVE_SCHEMA_PLACEHOLDER, in_connectionSettings, L"false")
          .GetStringValue();
  remove_placeholder_schema_ = (remove_empty_schema == "false") ? false : true;
}

void ULConnection::set_sqlprepare(const DSIConnSettingRequestMap& in_connectionSettings) {
  std::string allow_sql_prepare =
      GetOptionalSettingOrDefault(UL_ALLOW_SQLPREPARE, in_connectionSettings, L"false")
          .GetStringValue();
  allow_sqlprepare_ = (allow_sql_prepare == "false") ? false : true;
}

bool validate_jwt(const std::vector<std::string>& claims,
                  std::string nonce,
                  ILogger* m_log) {
  static std::string ecPubOmniSci =
      "-----BEGIN PUBLIC KEY-----\n"
      "MIGbMBAGByqGSM49AgEGBSuBBAAjA4GGAAQBH2N6dNG3vmZPHzoWYUFX2MkLN3nM\n"
      "0w1AdT2huvfMlWU+qXNu4TzFcUQPbIp/n4hnlJbMsSn+lApTxI9d8LSE0uAAnGH8\n"
      "Eimz0Do65pAtunajUjQ1rj7spq6JUXo54yaXRORu7olZX8USLA7gpHnbSy/fMdA0\n"
      "O3/PbZZNMZZ9RvEhgW0=\n"
      "-----END PUBLIC KEY-----\n";

  for (auto claim : claims) {
    std::vector<std::string> jwt;
    boost::split(jwt, claim, boost::is_any_of("."));
    std::string signature = jwt[2];
    std::string payload = jwt[0] + "." + jwt[1];
    rapidjson::Document body;
    if (body.Parse(shared::decode_base64(jwt[1])).HasParseError()) {
      m_log->LogError("OmniSciDriver",
                      "ULConnection",
                      "Enterprise (EE) validation",
                      "Invalid JWT body parse error");
      return false;
    }
    if (!body.HasMember("nonce") || !body["nonce"].IsString()) {
      m_log->LogError("OmniSciDriver",
                      "ULConnection",
                      "Enterprise (EE) validation",
                      "Invalid JWT content parse error 1");
      return false;
    }
    if (body["nonce"].GetString() != nonce) {
      m_log->LogError("OmniSciDriver",
                      "ULConnection",
                      "Enterprise (EE) validation",
                      "Invalid JWT conent parse error 2");
      return false;
    }

    rapidjson::Document header;
    if (header.Parse(shared::decode_base64(jwt[0])).HasParseError()) {
      m_log->LogError("OmniSciDriver",
                      "ULConnection",
                      "Enterprise (EE) validation",
                      "Invalid JWT header parse error");
      return false;
    }
    if (!header.HasMember("alg") || !header["alg"].IsString()) {
      m_log->LogError("OmniSciDriver",
                      "ULConnection",
                      "Enterprise (EE) validation",
                      "Invalid JWT algorithm");
      return false;
    }
    if (header["alg"].GetString() != std::string("ES512")) {
      std::string err = "Invalid JWT encryption supplied [" +
                        std::string(header["alg"].GetString()) + "]";
      m_log->LogError(
          "OmniSciDriver", "ULConnection", "Enterprise (EE) validation", err.c_str());
      return false;
    }
    bool trim_nulls = false;
    std::string decoded_signature = shared::decode_base64_uri(signature, trim_nulls);
    if (!ec_verify(payload, decoded_signature, ecPubOmniSci)) {
      m_log->LogError("OmniSciDriver",
                      "ULConnection",
                      "Enterprise (EE) validation",
                      "Invalid signature");
      return false;
    }
  }
  return true;
}

bool ULConnection::validate_ee_connection() {
  TServerStatus status;
  m_client->get_server_status(status);
  if ("ee" != status.edition) {
    return false;
  }
  TLicenseInfo license_info;
  std::string nonce = std::to_string(std::random_device()());
  m_client->get_license_claims(license_info, nonce);
  try {
    return validate_jwt(license_info.claims, nonce, m_log);
  } catch (std::runtime_error rE) {
    throw rE;
  }
}
