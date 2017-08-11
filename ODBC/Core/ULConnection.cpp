// =================================================================================================
///  @file ULConnection.cpp
///
///  UltraLight DSIConnection implementation.
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================


#include <boost/regex.hpp>
#include "ULConnection.h"
#include "gen-cpp/MapD.h"
#include <thrift/Thrift.h>

#include <thrift/transport/TSocket.h>
#include <thrift/protocol/TBinaryProtocol.h>
#include <thrift/transport/TBufferTransports.h>

#undef BOOST_HAS_PRAGMA_DETECT_MISMATCH
#include <boost/algorithm/string.hpp>

using namespace ::apache::thrift;
using namespace ::apache::thrift::protocol;
using namespace ::apache::thrift::transport;

#include "IDriver.h"
#include "IEnvironment.h"
#include "ILogger.h"
#include "ULStatement.h"
#include <sstream>
#include <vector>
#include <string>

#if !defined(SERVERTARGET) && (defined(WIN32) || defined(_WIN64))
    #include "ULConnectionDialog.h"
#endif

using namespace Simba::UltraLight;
using namespace Simba::DSI;



// Public ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULConnection::ULConnection(IEnvironment* in_environment) :
    DSIConnection(in_environment),
    m_log(in_environment->GetLog()),
    m_isConnected(false)
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULConnection", "ULConnection");

    // Default connection properties are set by the DSIConnection parent class, however they can be
    // overridden as in SetConnectionPropertyValues. See DSIConnProperties.h for more information on
    // default properties. Additionally, custom connection properties can be added, see 
    // GetCustomProperty(), GetCustomPropertyType(), IsCustomProperty(), and SetCustomProperty() on 
    // DSIConnection.
    SetConnectionPropertyValues();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULConnection::~ULConnection()
{
	; 
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::Connect(const DSIConnSettingRequestMap& in_connectionSettings)
{
	ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULConnection", "Connect");

	// The SimbaEngine SDK will call UpdateConnectionSettings() prior to calling this function.
	// This will ensure that all valid keys required to create a connection have been specified
	// and are stored within in_connectionSettings. When this function has has been called, all of
	// the required keys that were marked in UpdateConnectionSettings() are present in 
	// in_connectionSettings map, while the optional keys may or may not be present. Use
	// GetRequiredSetting()/GetOptionalSetting() to easily access key values in the map.
	//
	// This method should validate each of the incoming values and throw an error in the event
	// of an invalid value.

	// Store the DSN settings for use later, such as in retrieving the DSN that has been connected
	// to, if one has been used.
	m_connectionSettingsMap = in_connectionSettings;

	std::string hostp, serverp;
	const Variant *hostV, *serverV, *portV;

	bool gotHost = GetOptionalSetting(UL_HOST_KEY, in_connectionSettings, &hostV);
	bool gotServer = GetOptionalSetting(UL_SERVER_KEY, in_connectionSettings, &serverV);
	bool gotPort = GetOptionalSetting(UL_PORT_KEY, in_connectionSettings, &portV);


	if (!gotHost && !gotServer)
		ULTHROW(DIAG_INVALID_AUTH_SPEC, L"MDNoServerHost");
	if (gotHost && gotServer)
		hostp = hostV->GetStringValue();
	else if (gotServer)
		hostp = serverV->GetStringValue();
	else
		hostp = hostV->GetStringValue();

	std::vector<std::string> hostPortPair;
	boost::algorithm::split(hostPortPair, hostp, boost::algorithm::is_any_of(":"));
	std::string host;
	std::string portStr;
	if (gotPort)
		portStr = portV->GetStringValue();
	if (hostPortPair.size() == 1)
	{
		portStr = gotPort ? portV->GetStringValue() : "9091";
		host = hostp;
	}
	else if (hostPortPair.size() == 2)
	{
		host = hostPortPair[0];
		portStr = hostPortPair[1];
	}
	else
		ULTHROW(DIAG_INVALID_AUTH_SPEC, L"MDTooManyHostValues");

	for (int i = 0; i < portStr.size(); i++)
		if (!isdigit(portStr[i]))
			ULTHROW(DIAG_INVALID_AUTH_SPEC, L"MDPortNotNumeric");
	int port = atoi(portStr.c_str());

	simba_wstring w_uid = GetRequiredSetting(UL_UID_KEY, in_connectionSettings).GetStringValue();
	std::string uid = w_uid.GetAsPlatformString();
	simba_wstring w_pwd = GetRequiredSetting(UL_PWD_KEY, in_connectionSettings).GetStringValue();
	std::string pwd = w_pwd.GetAsPlatformString();
	simba_wstring w_database = GetRequiredSetting(UL_DATABASE_KEY, in_connectionSettings).GetStringValue();
	std::string database = w_database.GetAsPlatformString();
	simba_wstring w_maxRows = GetOptionalSettingOrDefault(UL_MAX_ROWS_KEY, in_connectionSettings, L"-1").GetStringValue();
	std::string maxRows = w_maxRows.GetAsPlatformString();
	boost::regex maxRowsEx("(^[+-]?\\d{1,}$)");
	if (!boost::regex_search(maxRows, maxRowsEx))
		ULTHROW(DIAG_INVALID_AUTH_SPEC, L"MDMaxRowsNotNumeric");
	m_maxRows = atoi(maxRows.c_str());
	if (!m_maxRows || m_maxRows < 0)
		m_maxRows = -1;
	m_uid = uid;
	m_pwd = pwd;
	m_server = host;
	m_port = port;
	m_database = database;
	simba_string version;

	boost::shared_ptr<apache::thrift::transport::TSocket> socket_;
	boost::shared_ptr<apache::thrift::transport::TTransport> transport_;
	boost::shared_ptr<apache::thrift::protocol::TProtocol> protocol_;

	try
	{
		socket_.reset(new apache::thrift::transport::TSocket(host, port));
		transport_.reset(new apache::thrift::transport::TBufferedTransport(socket_));
		protocol_.reset(new apache::thrift::protocol::TBinaryProtocol(transport_));
		m_client = (boost::shared_ptr<MapDClient>)new MapDClient(protocol_);

		transport_->open();

		m_client->connect(m_SessionId, m_uid, pwd, database);
		m_client->get_version(version);

	}
	catch (TMapDException& e)
	{
		ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"MDMapDException", e.error_msg);
	}
	catch (TException& te)
	{
		ULTHROW1(DIAG_CLIENT_CANT_CONNECT, L"MDThriftException", te.what());
	}
	SetProperty(DSI_CONN_DBMS_VER, AttributeData::MakeNewWStringAttributeData(simba_wstring(version)));
	SetProperty(DSI_CONN_DRIVER_VER, AttributeData::MakeNewWStringAttributeData(simba_wstring(version)));
	//SetProperty(DSI_CONN_CATALOG_NAME, AttributeData::MakeNewWStringAttributeData("N"));
	//	SetProperty(DSI_CONN_CATALOG_NAME_SEPARATOR, AttributeData::MakeNewWStringAttributeData("."));
	SetProperty(DSI_CONN_DATA_SOURCE_READ_ONLY, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_SERVER_NAME, AttributeData::MakeNewWStringAttributeData(m_server));
	SetProperty(DSI_CONN_USER_NAME, AttributeData::MakeNewWStringAttributeData(m_uid));
	//
	//  From this point, m_uid get used as a schema for catalog functions, but schemas are not 
	//  supported in MapD, only catalogs (databases), tables and columns.  Set m_uid to an 
	//  emptry string so it doesn't get misused.
	//
	m_uid = "";
	SetProperty(DSI_CONN_CURRENT_CATALOG, AttributeData::MakeNewWStringAttributeData(m_database));
	SetProperty(DSI_CONN_SPECIAL_CHARACTERS, AttributeData::MakeNewWStringAttributeData("$"));
	SetProperty(DSI_CONN_CATALOG_TERM, AttributeData::MakeNewWStringAttributeData("database"));
	SetProperty(DSI_CONN_SCHEMA_TERM, AttributeData::MakeNewWStringAttributeData(""));
	SetProperty(DSI_CONN_PROCEDURE_TERM, AttributeData::MakeNewWStringAttributeData(""));
	SetProperty(DSI_CONN_SEARCH_PATTERN_ESCAPE, AttributeData::MakeNewWStringAttributeData(""));
	SetProperty(DSI_CONN_MULTIPLE_ACTIVE_TXN, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_DESCRIBE_PARAMETER, AttributeData::MakeNewWStringAttributeData("N"));
//	SetProperty(DSI_CONN_IDENTIFIER_QUOTE_CHAR, AttributeData::MakeNewWStringAttributeData(""));
	SetProperty(DSI_CONN_DBMS_NAME, AttributeData::MakeNewWStringAttributeData("MapD Core"));
#ifdef _WIN64
	SetProperty(DSI_CONN_DRIVER_NAME, AttributeData::MakeNewWStringAttributeData("MapDDriver"));
#else
	SetProperty(DSI_CONN_DRIVER_NAME, AttributeData::MakeNewWStringAttributeData("MapDDriver32"));
#endif
	SetProperty(DSI_CONN_CONVERT_FUNCTIONS, AttributeData::MakeNewUInt32AttributeData(DSI_FN_CVT_CAST));
	SetProperty(DSI_CONN_SUPPORTED_SQL_TIME_CONVERSIONS, AttributeData::MakeNewUInt32AttributeData(DSI_CVT_TIME));
	SetProperty(DSI_CONN_SUPPORTED_SQL_TIMESTAMP_CONVERSIONS, AttributeData::MakeNewUInt32AttributeData(DSI_CVT_DATE 
		| DSI_CVT_TIMESTAMP));
	SetProperty(DSI_CONN_SUPPORTED_SQL_DATE_CONVERSIONS, AttributeData::MakeNewUInt32AttributeData(DSI_CVT_DATE
		| DSI_CVT_TIMESTAMP));
	SetProperty(DSI_CONN_CATALOG_LOCATION, AttributeData::MakeNewUInt16AttributeData(DSI_CL_START));
	SetProperty(DSI_CONN_CURSOR_COMMIT_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_CURSOR_ROLLBACK_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_CORRELATION_NAME, AttributeData::MakeNewUInt16AttributeData(0));

	SetProperty(DSI_CONN_CREATE_TABLE, AttributeData::MakeNewUInt32AttributeData(DSI_CT_CREATE_TABLE));
	SetProperty(DSI_CONN_CREATE_VIEW, AttributeData::MakeNewUInt32AttributeData(DSI_CV_CREATE_VIEW));
  	SetProperty(DSI_CONN_SCHEMA_USAGE, AttributeData::MakeNewUInt32AttributeData(DSI_SU_PROCEDURE_INVOCATION));
 	SetProperty(DSI_CONN_CATALOG_USAGE, AttributeData::MakeNewUInt32AttributeData(DSI_CU_PROCEDURE_INVOCATION));
//	SetProperty(DSI_CONN_CATALOG_USAGE, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_TIMEDATE_FUNCTIONS, AttributeData::MakeNewUInt32AttributeData(DSI_FN_TD_NOW | DSI_FN_TD_CURDATE |
		DSI_FN_TD_CURTIME | DSI_FN_TD_CURRENT_DATE | DSI_FN_TD_CURRENT_TIMESTAMP | DSI_FN_TD_DAYNAME | DSI_FN_TD_QUARTER |
		DSI_FN_TD_DAYOFMONTH | DSI_FN_TD_DAYOFWEEK | DSI_FN_TD_DAYOFYEAR | DSI_FN_TD_MONTH |
		DSI_FN_TD_WEEK | DSI_FN_TD_YEAR | DSI_FN_TD_HOUR | DSI_FN_TD_MINUTE | DSI_FN_TD_SECOND));
//  SetProperty(DSI_CONN_TIMEDATE_ADD_INTERVALS, AttributeData::MakeNewUInt32AttributeData(0));
//	SetProperty(DSI_CONN_TIMEDATE_DIFF_INTERVALS, AttributeData::MakeNewUInt32AttributeData(0));

	SetProperty(DSI_CONN_DYNAMIC_CURSOR_ATTRIBUTES1, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_KEYSET_CURSOR_ATTRIBUTES1, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_STATIC_CURSOR_ATTRIBUTES1, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_FORWARD_ONLY_CURSOR_ATTRIBUTES1, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_KEYSET_CURSOR_ATTRIBUTES2, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_STATIC_CURSOR_ATTRIBUTES2, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_CURSOR_COMMIT_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_CURSOR_ROLLBACK_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
//	SetProperty(DSI_CONN_TXN_CAPABLE, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_NON_NULLABLE_COLUMNS, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_CONCAT_NULL_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
//	SetProperty(DSI_CONN_GROUP_BY, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_IDENTIFIER_CASE, AttributeData::MakeNewUInt16AttributeData(DSI_IC_MIXED));
	SetProperty(DSI_CONN_MAX_INDEX_SIZE, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_MAX_ROW_SIZE, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_MAX_ROW_SIZE_INCLUDES_LONG, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_MAX_TABLES_IN_SELECT, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_NULL_COLLATION, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_ORDER_BY_COLUMNS_IN_SELECT, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_CURSOR_ROLLBACK_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_CURSOR_COMMIT_BEHAVIOR, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_QUOTED_IDENTIFIER_CASE, AttributeData::MakeNewUInt16AttributeData(DSI_IC_MIXED));
//	SetProperty(DSI_CONN_INTEGRITY, AttributeData::MakeNewUInt16AttributeData(0));  // Default is "N"
//	SetProperty(DSI_CONN_SUBQUERIES, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_MULT_RESULT_SETS, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_ACCESSIBLE_PROCEDURES, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_ACCESSIBLE_TABLES, AttributeData::MakeNewWStringAttributeData("Y"));
//	SetProperty(DSI_CONN_INTEGRITY, AttributeData::MakeNewUInt16AttributeData(0));  // Default is "N"
	SetProperty(DSI_CONN_OJ_CAPABILITIES, AttributeData::MakeNewUInt32AttributeData(DSI_OJ_LEFT));
	SetProperty(DSI_CONN_PROCEDURES, AttributeData::MakeNewWStringAttributeData("N"));

	SetProperty(DSI_CONN_LIKE_ESCAPE_CLAUSE, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_MAX_COLUMNS_IN_INDEX, AttributeData::MakeNewUInt16AttributeData(128));
	SetProperty(DSI_CONN_MAX_COLUMNS_IN_ORDER_BY, AttributeData::MakeNewUInt16AttributeData(0));
	SetProperty(DSI_CONN_MAX_COLUMNS_IN_SELECT, AttributeData::MakeNewUInt16AttributeData(4096));
	SetProperty(DSI_CONN_MAX_COLUMNS_IN_TABLE, AttributeData::MakeNewUInt16AttributeData(1024));
//	SetProperty(DSI_CONN_NUMERIC_FUNCTIONS, AttributeData::MakeNewUInt16AttributeData(0));  // Default should be OK
	SetProperty(DSI_CONN_ODBC_SQL_CONFORMANCE, AttributeData::MakeNewInt16AttributeData(SQL_OSC_CORE));
	SetProperty(DSI_CONN_OUTER_JOINS, AttributeData::MakeNewWStringAttributeData("Y"));
	SetProperty(DSI_CONN_SQL92_RELATIONAL_JOIN_OPERATORS, AttributeData::MakeNewUInt32AttributeData(DSI_SRJO_CROSS_JOIN));
	SetProperty(DSI_CONN_STRING_FUNCTIONS, AttributeData::MakeNewUInt32AttributeData(DSI_FN_STR_LENGTH |
		DSI_FN_STR_OCTET_LENGTH));
	SetProperty(DSI_CONN_SYSTEM_FUNCTIONS, AttributeData::MakeNewUInt32AttributeData(0));
	SetProperty(DSI_CONN_AGGREGATE_FUNCTIONS, AttributeData::MakeNewUInt32AttributeData(DSI_AF_ALL));
 //   SetProperty(DSI_CONN_DEFAULT_TXN_ISOLATION, AttributeData::MakeNewUInt16AttributeData(0));
 
	SetProperty(DSI_CONN_MAX_CATALOG_NAME_LEN, AttributeData::MakeNewUInt16AttributeData(128));
	//  TEST CODE for performance (next line only)
	SetProperty(DSI_CONN_EXPRESSIONS_IN_ORDERBY, AttributeData::MakeNewWStringAttributeData("N"));
	SetProperty(DSI_CONN_MAX_SCHEMA_NAME_LEN, AttributeData::MakeNewUInt16AttributeData(128));
	SetProperty(DSI_CONN_MAX_IDENTIFIER_LEN, AttributeData::MakeNewUInt16AttributeData(128));
    SetProperty(DSI_CONN_MAX_TABLE_NAME_LEN, AttributeData::MakeNewUInt16AttributeData(128));
   // SetProperty(DSI_CONN_IDENTIFIER_QUOTE_CHAR, AttributeData::MakeNewUInt16AttributeData(0));
//	SetProperty(DSI_CONN_TXN_ISOLATION_OPTION, AttributeData::MakeNewUInt32AttributeData(0));
//	SetProperty(DSI_CONN_BOOKMARK_PERSISTENCE, AttributeData::MakeNewUInt32AttributeData(0));

	//SetProperty(DSI_CONN_SCROLL_OPTIONS, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_SCROLL_CONCURRENCY, AttributeData::MakeNewUInt16AttributeData(0));       
	//SetProperty(DSI_CONN_POS_OPERATIONS, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_LOCK_TYPES, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_NEED_LONG_DATA_LEN, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_DATABASE_NAME, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_ACTIVE_STATEMENTS, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_ACTIVE_CONNECTIONS, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_DATA_SOURCE_NAME, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_GETDATA_EXTENSIONS, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_OWNER_TERM, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_OWNER_USAGE, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(Simba::DSI::DSI_DRIVER_FILE_USAGE, AttributeData::MakeNewUInt16AttributeData(0));
	//SetProperty(DSI_CONN_ACTIVE_STATEMENTS, AttributeData::MakeNewUInt16AttributeData(0));	
	
    m_isConnected = true;
}

void ULConnection::VerifyRequiredSetting(
	const simba_wstring& in_settingName,
	const Simba::DSI::DSIConnSettingRequestMap& in_connectionSettings,
	Simba::DSI::DSIConnSettingResponseMap& out_connectionSettings,
	bool in_allowEmpty)
{
	ENTRANCE_LOG(m_log, "Simba::Quickstart", "ULConnection", "VerifyRequiredSettings");

	// Right now, all connection attributes of server, pwd, uid and db are required, so throw an
	// exception if any are left empty.
	simba_wstring w_str = GetRequiredSetting(in_settingName, in_connectionSettings).GetStringValue();
	if (!in_allowEmpty && w_str.IsEmpty())
		ULTHROW1(DIAG_INVALID_STR_OR_BUFFER_LENGTH, L"MDEmptyConnectAttr", in_settingName);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IStatement* ULConnection::CreateStatement()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULConnection", "CreateStatement");
    return new ULStatement(this);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::Disconnect()
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULConnection", "Disconnect");
	try
	{
		m_client->disconnect(m_SessionId);
	}
	catch (TMapDException& e)
	{
		ULTHROW1(DIAG_CONN_FAILURE_IN_TRANSACTION, L"MDMapDException", e.error_msg);
	}
	catch (TException& te)
	{
		ULTHROW1(DIAG_CONN_FAILURE_IN_TRANSACTION, L"MDThriftException", te.what());
	}
    m_isConnected = false;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ILogger* ULConnection::GetLog()
{
    // This implementation uses one log for the entire driver, however it's possible to also use a
    // separate log for each connection, thus enabling better debugging of multiple connections
    // at once.
    return m_log;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULConnection::PromptDialog(
    DSIConnSettingResponseMap& in_connResponseMap,
    DSIConnSettingRequestMap& io_connectionSettings,
    HWND in_parentWindow,
    PromptType in_promptType)
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULConnection", "PromptDialog");

    // Avoid compiler warnings.
    UNUSED(in_connResponseMap);


#if !defined(SERVERTARGET) && (defined(WIN32) || defined(_WIN64))

    return ULConnectionDialog::Prompt(
        io_connectionSettings,
        m_log,
        in_parentWindow,
        (PROMPT_REQUIRED == in_promptType));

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
    DSIConnSettingResponseMap& out_connectionSettings)
{
    ENTRANCE_LOG(m_log, "MapD::MapDDriver", "ULConnection", "UpdateConnectionSettings");

    // This function will receive all incoming connection settings as specified in the DSN used to 
    // establish the connection.  Use the VerifyRequiredSetting()/VerifyOptionalSetting() utility
    // functions to ensure that all required and optional keys are present to establish a 
    // connection. If any required values are missing, then the driver will fail to connect or call 
    // PromptDialog(), depending on the connection settings. If all required values are present,
    // then Connect() will be called.
    //
    // If a key is missing from the DSN, then add it to the out_connectionSettings.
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
	try
	{
		VerifyRequiredSetting(UL_SERVER_KEY, in_connectionSettings, out_connectionSettings, FALSE);
	}
	catch (Simba::Support::ErrorException e)
	{
		VerifyRequiredSetting(UL_HOST_KEY, in_connectionSettings, out_connectionSettings, FALSE);
	}
	VerifyRequiredSetting(UL_DATABASE_KEY, in_connectionSettings, out_connectionSettings, FALSE);
}


// Private =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::DoReset()
{
    // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULConnection::SetConnectionPropertyValues()
{
	; // Set at connect time only.
}
