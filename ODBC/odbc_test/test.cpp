
#include "pch.h"
#if _WIN32
#include <Windows.h>
#include <odbcinst.h>
#endif
#include <sql.h>
#include <sqlext.h>
#include <sqltypes.h>
#include <array>
#include <boost/program_options.hpp>

#include <chrono>
#include <exception>
#include <future>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <regex>
#include "base_tble.h"
#include "gtest/gtest.h"
#include "utils.h"

namespace po = boost::program_options;
// make options global to easily allow individual test access.
po::variables_map vm;

#define ERR_TEST(rc, handle, htype)                                   \
  if (rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO) {             \
    FAIL() << "RC = " << rc << ":" << get_sql_details(handle, htype); \
  }
// Default values set in arg processing
std::wstring DSN_connection::default_connection_str;
std::wstring Driver_connection::default_connection_str;

/*
 *  SQLConnect Test
 */

TEST(ODBCTests, Test01a_SQLConnect) {
  /* As this is a test of the connection the function does not
     use any of the L_Connection classes */
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // sets odbc version 3 value into henv
  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name =
      const_cast<SQLWCHAR*>(DSN_connection::default_connection_str.c_str());

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  rc = SQLDisconnect(hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);
}

TEST(ODBCTests, Test01b_SQL_Connect_non_numeric_max_rows) {
  /* As this is a test of the connection the function does not
     use any of the L_Connection classes */
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // sets odbc version 3 value into henv
  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"E_MAX_ROW_NONNUMERIC");

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_ERROR);

  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  SQLINTEGER sqlcode;
  SQLSMALLINT length;
  rc = SQLGetDiagRec(SQL_HANDLE_DBC,
                     hdbc,
                     1,
                     &sqlstate[0],
                     &sqlcode,
                     &buffer[0],
                     SQL_MAX_MESSAGE_LENGTH + 1,
                     &length);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
  std::string details(&buffer[0], &buffer[length]);

  ASSERT_TRUE(details.find("numeric"));
}

TEST(ODBCTests, Test01c_SQL_Connect_non_numeric_portnumber) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"E_PORTNUM_NONNUMERIC");

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_ERROR);

  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  SQLINTEGER sqlcode;
  SQLSMALLINT length;
  rc = SQLGetDiagRec(SQL_HANDLE_DBC,
                     hdbc,
                     1,
                     &sqlstate[0],
                     &sqlcode,
                     &buffer[0],
                     SQL_MAX_MESSAGE_LENGTH + 1,
                     &length);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
  std::string details(&buffer[0], &buffer[length]);

  ASSERT_TRUE(details.find("numeric"));
}

TEST(ODBCTests, Test01d_SQL_Connect_two_port_numbers) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"E_PORTNUM_TWO_SPECIFIED");

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_ERROR);

  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  SQLINTEGER sqlcode;
  SQLSMALLINT length;
  rc = SQLGetDiagRec(SQL_HANDLE_DBC,
                     hdbc,
                     1,
                     &sqlstate[0],
                     &sqlcode,
                     &buffer[0],
                     SQL_MAX_MESSAGE_LENGTH + 1,
                     &length);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
  std::string details(&buffer[0], &buffer[length]);

  ASSERT_TRUE(details.find("numeric"));
}

TEST(ODBCTests, Test01e_SQL_Connect_no_portnum) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"E_PORTNUM_NOT_SPECIFIED");

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_ERROR);

  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  SQLINTEGER sqlcode;
  SQLSMALLINT length;
  rc = SQLGetDiagRec(SQL_HANDLE_DBC,
                     hdbc,
                     1,
                     &sqlstate[0],
                     &sqlcode,
                     &buffer[0],
                     SQL_MAX_MESSAGE_LENGTH + 1,
                     &length);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
  std::string details(&buffer[0], &buffer[length]);

  ASSERT_TRUE(details.find("not present"));
}

TEST(ODBCTests, Test01f_SQL_Connect_server_and_host) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"E_HOSTNAME_TWO_SPECIFIED");

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_ERROR);

  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  SQLINTEGER sqlcode;
  SQLSMALLINT length;
  rc = SQLGetDiagRec(SQL_HANDLE_DBC,
                     hdbc,
                     1,
                     &sqlstate[0],
                     &sqlcode,
                     &buffer[0],
                     SQL_MAX_MESSAGE_LENGTH + 1,
                     &length);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
  std::string details(&buffer[0], &buffer[length]);

  ASSERT_TRUE(details.find("not both"));
}

// NOTE If neither host or server is specified, the error is caught
// by other suppliers code.
TEST(ODBCTests, Test01g_SQL_incorrect_protocol) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"E_PROTOCOL_INCORRECT");

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_ERROR);

  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  SQLINTEGER sqlcode;
  SQLSMALLINT length;
  rc = SQLGetDiagRec(SQL_HANDLE_DBC,
                     hdbc,
                     1,
                     &sqlstate[0],
                     &sqlcode,
                     &buffer[0],
                     SQL_MAX_MESSAGE_LENGTH + 1,
                     &length);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
  std::string details(&buffer[0], &buffer[length]);

  ASSERT_TRUE(details.find("invalid"));
}

/*
 *  SQLDriverConnect Test
 */

TEST(ODBCTests, Test02_SQLDriverConnect) {
  /* As this is a test of the connection the function does not
  use any of the L_Connection classes */

  // Allocate henv
  HENV henv = SQL_NULL_HENV;
  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // Sets odbc version (3) into henv
  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  // Allocate hdbc based on henv
  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  // Sets timeout into hdbc
  rc = SQLSetConnectAttr(hdbc, SQL_LOGIN_TIMEOUT, (SQLPOINTER)5, 0);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);
  // Open connection
  SQLWCHAR* connection_str =
      const_cast<SQLWCHAR*>(Driver_connection::default_connection_str.c_str());

  HWND null_desktopHandle = nullptr;

  rc = SQLDriverConnect(hdbc,
                        null_desktopHandle,
                        connection_str,
                        SQL_NTS,
                        NULL,
                        SQL_NTS,
                        NULL,
                        SQL_DRIVER_COMPLETE);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  rc = SQLDisconnect(hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);
}

/*
 *  SQLExecDirect insert / select using bind col
 */

TEST(ODBCTests, Test03a_SQL_string_insert_select) {
  std::wstring connection_str = Driver_connection::default_connection_str +
                                L";MAX_ROWS=10;QUOTE_TEXT_ESCAPE="
                                L"true;REMOVE_SCHEMA_PLACEHOLDER=true";
  Driver_connection conn(connection_str);
  Table_tt1 bt_tble(conn);
  bt_tble.create_table();
  bt_tble.load_data();
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(conn.get_connection());

    bt_tble.bind_param(hstmt, Param_type::input_output);
    bt_tble.max_bind_data();
    // adds a single quote and lf processing into the text field
    // to test their processing.
    // WRT to driver optionL QUOTE_TEXT_ESCAPE
    // Note changes in the back end removed the need for the option LF_TEXT_ESCAPE
    bt_tble.add_special_char_to_text();

    RETCODE rc = SQLPrepare(
        hstmt, const_cast<SQLWCHAR*>(Table_tt1::param_insert_stm.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    rc = SQLExecute(hstmt);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(conn.get_connection());

    bt_tble.bind_col(hstmt);
    bt_tble.zero_bind_data();

    std::string dbname = vm["dbname"].as<std::string>();
    std::wstring dbw(dbname.begin(), dbname.end());
    std::wstring sql_statement = L"select * from " + dbw + L"..tt_1 limit 0 , 1000 ;\r";
    RETCODE rc =
        SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statement.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    while (true) {
      rc = SQLFetch(hstmt);
      if (rc == SQL_NO_DATA)
        break;
      else
        ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

      ASSERT_TRUE(bt_tble.test_reference_values());
    }
  }
}

TEST(ODBCTests, Test03b_SQL_insert_select) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Table_tt2 bt_tble(dr_conn);
  bt_tble.create_table();
  bt_tble.load_data();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  bt_tble.bind_col(hstmt);
  bt_tble.zero_bind_data();

  std::wstring sql_statement = L"select * from tt_2";
  RETCODE rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statement.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  ASSERT_TRUE(bt_tble.test_max_values());
}

TEST(ODBCTests, Test03c_SQL_insert_select_with_quoted_identifier) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Table_tt2_with_quoted_identifier bt_tble(dr_conn);
  bt_tble.create_table();
  bt_tble.load_data();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  bt_tble.bind_col(hstmt);
  bt_tble.zero_bind_data();

  std::wstring sql_statement = Table_tt2_with_quoted_identifier::sql_select;
  RETCODE rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statement.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  ASSERT_TRUE(bt_tble.test_max_values());
}

namespace {
void run_query_assert_success(Driver_connection& dr_conn,
                              const std::wstring& ddl_statement) {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  RETCODE rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ddl_statement.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
}
}  // namespace

TEST(ODBCTests, Test03d_DDL_with_quoted_identifier) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);
  run_query_assert_success(dr_conn, L"DROP USER IF EXISTS \"test_user@testing.com\"");
  run_query_assert_success(
      dr_conn, L"CREATE USER \"test_user@testing.com\" (password='Testing123')");
  run_query_assert_success(dr_conn, L"DROP USER \"test_user@testing.com\"");
}

/*
 * SQLGetInfo test - gets version information
 */

TEST(ODBCTests, Test04_SQLGetInfo) {
  DSN_connection conn(DSN_connection::default_connection_str);
  constexpr SQLSMALLINT v_string_size = 60;
  std::array<wchar_t, v_string_size> v1_string;

  // TODO get the reference copy of the version
  // Don't want to be changing this test every time
  // the version changes!

  // Check SQL_ODBC_VER - can be very different on windows cf to Linux
  RETCODE rc = SQLGetInfo(
      conn.get_connection(), SQL_ODBC_VER, &v1_string[0], v_string_size, nullptr);
  ASSERT_EQ(rc, SQL_SUCCESS);

// Check SQL_DRIVER_ODBC_VER
#ifdef WIN32
  std::wstring version(L"03");
#else
  std::wstring version(L"03.80");
#endif
  std::array<wchar_t, v_string_size> v2_string;
  SQLSMALLINT size = 0;
  rc = SQLGetInfo(
      conn.get_connection(), SQL_DRIVER_ODBC_VER, &v2_string[0], v_string_size, &size);
  ASSERT_EQ(rc, SQL_SUCCESS);

  size /= 4;
  std::wstring working_version(&v2_string[0], &v2_string[size]);
  ASSERT_EQ(version, working_version);
  std::array<SQLWCHAR, 1024> dbname;
  SQLSMALLINT return_bytes;
  rc = SQLGetInfo(conn.get_connection(),
                  SQL_DATABASE_NAME,
                  const_cast<SQLWCHAR*>(&dbname[0]),
                  (SQLSMALLINT)dbname.size(),
                  &return_bytes);
  ASSERT_EQ(rc, SQL_SUCCESS);
  std::wstring dbname_str(const_cast<SQLWCHAR*>(&dbname[0]));
  ASSERT_TRUE(dbname_str == L"mapd" || dbname_str == L"omnisci");
}

TEST(ODBCTests, Test05_SQLTable) {
  DSN_connection conn(DSN_connection::default_connection_str);
  RETCODE rc;
  Table_tt2 bt_tble2(conn);

  bt_tble2.create_table();
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(conn.get_connection());
  std::array<unsigned char, 1024> db_name;
  std::array<unsigned char, 1024> schema_name;
  std::array<unsigned char, 1024> table_name;
  std::array<unsigned char, 1024> table_type;
  std::array<unsigned char, 1024> remarks;
  int i = 1;
  SQLLEN strlen_or_ind;
  rc = SQLBindCol(
      hstmt, (SQLUSMALLINT)i++, SQL_C_CHAR, &db_name[0], db_name.size(), &strlen_or_ind);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindCol(hstmt,
                  (SQLUSMALLINT)i++,
                  SQL_C_CHAR,
                  &schema_name[0],
                  schema_name.size(),
                  &strlen_or_ind);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindCol(hstmt,
                  (SQLUSMALLINT)i++,
                  SQL_C_CHAR,
                  &table_name[0],
                  table_name.size(),
                  &strlen_or_ind);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindCol(hstmt,
                  (SQLUSMALLINT)i++,
                  SQL_C_CHAR,
                  &table_type[0],
                  table_type.size(),
                  &strlen_or_ind);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindCol(
      hstmt, (SQLUSMALLINT)i++, SQL_C_CHAR, &remarks[0], remarks.size(), &strlen_or_ind);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLTables(hstmt,
                 (SQLWCHAR*)SQL_ALL_CATALOGS,
                 SQL_NTS,
                 (SQLWCHAR*)L"",
                 SQL_NTS,
                 (SQLWCHAR*)L"",
                 SQL_NTS,
                 (SQLWCHAR*)L"",
                 SQL_NTS);
  unsigned int index = 0;
  while (true) {
    rc = SQLFetch(hstmt);
    if (rc == SQL_NO_DATA)
      break;
    else
      ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    index++;
  }
  ASSERT_TRUE(index > 0);
}

/*
 * SQLTablePrivilegestest
 */
void sqlTablePrivileges(Driver_connection& dr_conn, std::string input_table_name);

TEST(ODBCTests, Test05_SQLTablePrivileges) {
  // Calls get_users, get_db_object_privs and get_tables
  // Add a version of this test to look at users other than mapd (JDBC does
  // this)
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Table_tt2 bt_tble2(dr_conn);
  bt_tble2.create_table();

  sqlTablePrivileges(dr_conn, bt_tble2.tablename());
  sqlTablePrivileges(dr_conn, std::string(""));
  Table_tt3 bt_tble3(dr_conn);
  bt_tble3.create_table();
  sqlTablePrivileges(dr_conn, std::string(""));
}
void sqlTablePrivileges(Driver_connection& dr_conn, std::string input_table_name) {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  RETCODE rc;
  {
    std::wstring wt_name(input_table_name.begin(), input_table_name.end());
    rc = SQLTablePrivileges(
        hstmt, NULL, 0, NULL, 0, const_cast<SQLWCHAR*>(wt_name.c_str()), SQL_NTS);
  }

  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  /* Bind permission columns */
  std::array<SQLCHAR, 128 + 1> catalog;
  SQLLEN return_bytes;
  rc = SQLBindCol(hstmt, 1, SQL_C_CHAR, &catalog[0], catalog.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> schema;
  rc = SQLBindCol(hstmt, 2, SQL_C_CHAR, &schema[0], schema.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> tablename;
  rc = SQLBindCol(hstmt, 3, SQL_C_CHAR, &tablename[0], tablename.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> grantor;
  rc = SQLBindCol(hstmt, 4, SQL_C_CHAR, &grantor[0], grantor.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> grantee;
  rc = SQLBindCol(hstmt, 5, SQL_C_CHAR, &grantee[0], grantee.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> privilege;
  rc = SQLBindCol(hstmt, 6, SQL_C_CHAR, &privilege[0], privilege.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> grantable;
  rc = SQLBindCol(hstmt, 7, SQL_C_CHAR, &grantable[0], grantable.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  static std::set<std::string> privilege_set = {std::string("SELECT"),
                                                std::string("INSERT"),
                                                std::string("CREATE"),
                                                std::string("TRUNCATE")};
  unsigned int row_count = 0;
  while (true) {
    rc = SQLFetch(hstmt);
    if (rc == SQL_NO_DATA)
      break;
    else
      ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    std::string tble_name((char*)&tablename[0]);
    ASSERT_NE(tble_name.length(), 0UL);
    std::transform(tble_name.begin(), tble_name.end(), tble_name.begin(), [](char c) {
      return static_cast<char>(::tolower(c));
    });
    if (input_table_name.length() != 0) {
      std::transform(input_table_name.begin(),
                     input_table_name.end(),
                     input_table_name.begin(),
                     [](char c) { return static_cast<char>(::tolower(c)); });
      ASSERT_EQ(tble_name, input_table_name);
    }
    std::string priv_name((char*)&privilege[0]);
    ASSERT_NE(0UL, privilege_set.count(priv_name));
    std::string grantee_str((char*)&grantee[0]);
    ASSERT_NE(grantee_str.length(), 0UL);
    ++row_count;
  }
  // for no input table name should get more that one table returned;
  if (input_table_name.length() == 0) {
    ASSERT_GT(row_count, 4U);
  }
}

enum class DB_FIELDS : unsigned short {
  catalog = 1,
  schema = 2,
  tableName = 3,
  columnName = 4,
  dataType = 5,
  typeName = 6,
  columnSize = 7,
  bufferLength = 8,
  decimalDigits = 9,
  numPrecRadix = 10,
  nullable = 11,
  remarks = 12,
  columnDefault = 13,
  sqlDataType = 14,
  dateTimeSubtypeCode = 15,
  charOctetLength = 16,
  ordinalPosition = 17,
  isNullable = 18
};
const std::map<DB_FIELDS, int> fields = {{DB_FIELDS::catalog, SQL_C_CHAR},
                                         {DB_FIELDS::schema, SQL_C_CHAR},
                                         {DB_FIELDS::tableName, SQL_C_CHAR},
                                         {DB_FIELDS::columnName, SQL_C_CHAR},
                                         {DB_FIELDS::dataType, SQL_C_SSHORT},
                                         {DB_FIELDS::typeName, SQL_C_CHAR},
                                         {DB_FIELDS::columnSize, SQL_C_CHAR},
                                         {DB_FIELDS::bufferLength, SQL_C_SLONG},
                                         {DB_FIELDS::decimalDigits, SQL_C_SSHORT},
                                         {DB_FIELDS::numPrecRadix, SQL_C_SSHORT},
                                         {DB_FIELDS::nullable, SQL_C_SSHORT},
                                         {DB_FIELDS::remarks, SQL_C_CHAR},
                                         {DB_FIELDS::columnDefault, SQL_C_CHAR},
                                         {DB_FIELDS::sqlDataType, SQL_C_SSHORT},
                                         {DB_FIELDS::dateTimeSubtypeCode, SQL_C_SSHORT},
                                         {DB_FIELDS::charOctetLength, SQL_C_SLONG},
                                         {DB_FIELDS::ordinalPosition, SQL_C_SLONG},
                                         {DB_FIELDS::isNullable, SQL_C_CHAR}};

void sql_columns(Base_tble* bt_tble, Driver_connection& dr_conn);

TEST(ODBCTests, Test05a_SQLColumns) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Table_tt2 bt_tble2(dr_conn);
  bt_tble2.create_table();
  sql_columns(&bt_tble2, dr_conn);

  // Re-enable when time stamps are back
  Table_tt3 bt_tble3(dr_conn);
  bt_tble3.create_table();
  sql_columns(&bt_tble3, dr_conn);

  Table_tt4 bt_tble4(dr_conn);
  bt_tble4.create_table();
  sql_columns(&bt_tble4, dr_conn);
}

/*
 * SQLTables
 */
void sql_columns(Base_tble* bt_tble, Driver_connection& dr_conn) {
  constexpr size_t BUFF_SIZE = 1025;
  constexpr size_t num_columns = 18;

  struct DataBinding {
    SQLSMALLINT TargetType = -1;
    std::array<char, BUFF_SIZE> TargetValuePtr;
    SQLLEN StrLen_or_Ind;
  } dataBinding[num_columns];  // Baecause of the std::array num_columns must be
                               // constexpr

  RETCODE rc;

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  for (auto db_enum : fields) {
    auto i = static_cast<std::underlying_type<DB_FIELDS>::type>(db_enum.first) - 1;

    rc = SQLBindCol(hstmt,
                    static_cast<std::underlying_type<DB_FIELDS>::type>(db_enum.first),
                    boost::numeric_cast<SQLSMALLINT>(db_enum.second),
                    &(dataBinding[i].TargetValuePtr),
                    BUFF_SIZE,
                    &(dataBinding[i].StrLen_or_Ind));
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }
  std::string tmp_name = bt_tble->tablename();
  std::wstring wide_name(tmp_name.begin(), tmp_name.end());

  // Escape the first '_' in any table name.  Table names
  // in SQLColumn is a sql type pattern '_' = any char
  size_t pos = std::string::npos;
  if ((pos = wide_name.find(L'_')) != std::string::npos)
    wide_name.insert(pos, L"\\");

  rc =
      SQLColumns(hstmt, NULL, 0, NULL, 0, (SQLWCHAR*)wide_name.c_str(), SQL_NTS, NULL, 0);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  int column_cnt = 0;
  while (true) {
    rc = SQLFetch(hstmt);
    if (rc == SQL_NO_DATA_FOUND) {
      break;
    }
    if (rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO) {
      ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    }
    auto table_name_idx =
        static_cast<std::underlying_type<DB_FIELDS>::type>(DB_FIELDS::tableName) - 1;
    ASSERT_NE(dataBinding[table_name_idx].StrLen_or_Ind, SQL_NULL_DATA);
    std::string returned_name((char*)&(dataBinding[table_name_idx].TargetValuePtr));
    ASSERT_EQ(returned_name, tmp_name);

    auto column_name_idx =
        static_cast<std::underlying_type<DB_FIELDS>::type>(DB_FIELDS::columnName) - 1;
    ASSERT_NE(dataBinding[column_name_idx].StrLen_or_Ind, SQL_NULL_DATA);

    column_cnt++;
  }
  // ASSERT_EQ(column_cnt, 5);
}
/*
 * SQLGetFunctions
 */

// Utility for test 6.  Checks that the supplied functions ids
// are avaliable.
void supported_function(HDBC hdbc, SQLUSMALLINT funcId) {
  SQLUSMALLINT supported = 0;
  RETCODE rc = SQLGetFunctions(hdbc, funcId, &supported);
  EXPECT_EQ(rc, SQL_SUCCESS);
  EXPECT_EQ(supported, SQL_TRUE);
}

TEST(ODBCTests, Test06_properties) {
  // SQL_API_SQLSETCONNECTATTR
  Driver_connection conn(Driver_connection::default_connection_str);
  std::array<SQLUSMALLINT, 4> prop{SQL_API_SQLALLOCHANDLE,
                                   SQL_API_SQLBINDPARAMETER,
                                   SQL_API_SQLGETDIAGREC,
                                   SQL_API_SQLGETDIAGFIELD};

  for (auto value : prop)
    supported_function(conn.get_connection(), value);
}

/*
 *  SQLExecDirect insert using bind param / select using bind col
 */

TEST(ODBCTests, Test07_load_max_bindp_fetch_bindc_nums) {
  DSN_connection dr_conn(DSN_connection::default_connection_str);

  Table_tt2 bt_tble(dr_conn);
  bt_tble.create_table();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  bt_tble.bind_param(hstmt, Param_type::input);

  RETCODE rc = SQLPrepare(
      hstmt, const_cast<SQLWCHAR*>(Table_tt2::param_insert_stm.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  // Load the table
  rc = SQLExecute(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  rc = SQLFreeStmt(hstmt, SQL_UNBIND);
  bt_tble.bind_col(hstmt);
  bt_tble.zero_bind_data();

  rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(Table_tt2::sql_select.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  ASSERT_TRUE(bt_tble.test_max_values());
}

TEST(ODBCTests, Test07x_load_min_bindp_fetch_bindc_nums) {
  DSN_connection dr_conn(DSN_connection::default_connection_str);

  Table_tt2 bt_tble(dr_conn);
  bt_tble.create_table();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  bt_tble.min_bind_data();

  bt_tble.bind_param(hstmt, Param_type::input);

  RETCODE rc = SQLPrepare(
      hstmt, const_cast<SQLWCHAR*>(Table_tt2::param_insert_stm.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  // Load the table
  rc = SQLExecute(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  rc = SQLFreeStmt(hstmt, SQL_UNBIND);
  bt_tble.bind_col(hstmt);
  bt_tble.zero_bind_data();

  rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(Table_tt2::sql_select.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  ASSERT_TRUE(bt_tble.test_min_values());
}

TEST(ODBCTests, Test07a_prepare_geom) {
  DSN_connection dr_conn(DSN_connection::default_connection_str);
  Table_tt4 bt_tble(dr_conn);
  bt_tble.create_table();
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());

    bt_tble.bind_param(hstmt, Param_type::input);

    RETCODE rc = SQLPrepare(
        hstmt, const_cast<SQLWCHAR*>(Table_tt4::param_insert_stm.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLExecute(hstmt);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());

    bt_tble.bind_col(hstmt);

    RETCODE rc = SQLExecDirect(
        hstmt, const_cast<SQLWCHAR*>(Table_tt4::sql_select.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLFetch(hstmt);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    ASSERT_TRUE(bt_tble.test_reference_values());
  }
}

TEST(ODBCTests, Test08_load_bindp_fetch_bindc_tm) {
  DSN_connection dr_conn(DSN_connection::default_connection_str);

  Table_tt3 bt_tble(dr_conn);
  bt_tble.create_table();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  RETCODE rc = SQLPrepare(
      hstmt, const_cast<SQLWCHAR*>(Table_tt3::param_insert_stm.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  bt_tble.bind_param(hstmt, Param_type::input);
  // Load the table
  rc = SQLExecute(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  rc = SQLFreeStmt(hstmt, SQL_UNBIND);

  bt_tble.bind_col(hstmt);
  bt_tble.zero_bind_data();

  rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(Table_tt3::sql_select.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  ASSERT_TRUE(bt_tble.test_reference_values());
}

TEST(ODBCTests, Test08a_year_fn_tm) {
  DSN_connection dr_conn(DSN_connection::default_connection_str);

  Table_tt3 bt_tble(dr_conn);
  bt_tble.create_table();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  RETCODE rc = SQLPrepare(
      hstmt, const_cast<SQLWCHAR*>(Table_tt3::param_insert_stm.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  bt_tble.bind_param(hstmt, Param_type::input);
  // Load the table
  rc = SQLExecute(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  rc = SQLFreeStmt(hstmt, SQL_UNBIND);

  rc = SQLExecDirect(
      hstmt, const_cast<SQLWCHAR*>(Table_tt3::sql_select_year_fn.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
}

/*
 *  SQLExecDirect insert using bind param / select using bind col
 */

TEST(ODBCTests, Test09_retrieve_geom) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Table_tt4 bt_tble(dr_conn);
  bt_tble.create_table();
  bt_tble.load_data();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  bt_tble.bind_col(hstmt);
  bt_tble.zero_bind_data();

  RETCODE rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(Table_tt4::sql_select.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  rc = SQLFetch(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  ASSERT_TRUE(bt_tble.test_reference_values());
}

// NOTE These tests need an encrypted server to talk to
// by other suppliers code.
TEST(ODBCTests, Test10a_SQL_binary_secure_connect) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"W_SECURE_BINARY");

  std::wcerr << L"[          ] dns = " << dsn_name << L"\n";
  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);

  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  rc = SQLDisconnect(hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);
}

// NOTE These tests need an encrypted server to talk to
// by other suppliers code.
TEST(ODBCTests, Test10b_SQL_http_secure_connect) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV)

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"W_HTTPS");
  std::wcerr << L"[          ] dns = " << dsn_name << L"\n";
  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  rc = SQLDisconnect(hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);
}

// NOTE These tests need an encrypted server to talk to
// by other suppliers code.
TEST(ODBCTests, Test11_SQL_http_connect) {
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV)

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);

  SQLWCHAR* dsn_name = const_cast<SQLWCHAR*>(L"W_HTTP");
  std::wcerr << L"[          ] dns = " << dsn_name << L"\n";
  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  rc = SQLDisconnect(hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ERR_TEST(rc, hdbc, SQL_HANDLE_DBC);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ERR_TEST(rc, henv, SQL_HANDLE_ENV);
}

TEST(ODBCTests, Test12_type_info) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  RETCODE rc = SQLGetTypeInfo(hstmt, SQL_CHAR);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
}
using namespace std::literals;
int fn_p(int target, int sleep_time) {
  // Run this task from a bunch of threads.
  // The table has been loaded with many records, each with an unique
  // p_int value.  Selecting where p_int == target will return a single
  // record.
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  SQLSMALLINT i = 1;
  if (sleep_time > 0) {
    std::this_thread::sleep_for(std::chrono::seconds(sleep_time));
  }
  SQLSMALLINT l_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  RETCODE rc = SQLBindCol(hstmt, i++, SQL_C_SSHORT, &l_small_int, sizeof(l_small_int), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  SQLINTEGER l_int = 0;
  rc = SQLBindCol(hstmt, i++, SQL_C_SLONG, &l_int, sizeof(l_int), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  SQLBIGINT l_big_int = 0;
  rc = SQLBindCol(hstmt, i++, SQL_C_SBIGINT, &l_big_int, sizeof(l_big_int), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  SQLREAL l_real = 0;
  rc = SQLBindCol(hstmt, i++, SQL_C_FLOAT, &l_real, sizeof(l_real), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  SQLDOUBLE l_double = (std::numeric_limits<SQLDOUBLE>::max)();
  rc = SQLBindCol(hstmt, i++, SQL_C_DOUBLE, &l_double, sizeof(l_double), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  std::wstring sql_statement =
      L"select * from tt_2 where p_int = " + std::to_wstring(target);
  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statement.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLFetch(hstmt);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  return (l_int);
}

TEST(ODBCTests, Test13_parallel) {
  // Some of our customers call the ODBC driver from products like tableau
  // server,
  // which form a number of connection to the db in a pool.  This is an
  // attempt to emulate that kind of environment.
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Table_tt2 bt_tble(dr_conn);
  bt_tble.create_table();
  // Loads a 1000 records into the table, with p_int values from 0 to 999.
  constexpr unsigned int num_rec = 1000;
  bt_tble.load_data(num_rec);
  constexpr int num_threads = 10;
  constexpr unsigned int thread_sleep = 1;
  std::array<std::future<int>, num_threads> futures;
  // Start num_threads tasks each with their own connection to the
  // database.
  for (size_t target = 0; target < futures.size(); target++) {
    futures[target] = std::async(std::launch::async, fn_p, target, thread_sleep);
  }
  for (size_t target = 0; target < futures.size(); target++)
    futures[target].get();
}

TEST(ODBCTests, Test14_SQL_prepare_on_select) {
  Driver_connection dr_conn(Driver_connection::default_connection_str +
                            L";ALLOW_SQLPREPARE=true");
  Table_sqlprepare bt_tble(dr_conn);
  // The test creates three different tables; the first with
  // a single m_text16 TEXT encoding dict(16)) column the next
  // with two columns - (m_int INTEGER, m_text16 TEXT encoding dict(16)).
  // The last with two similar columns - (m_text16 TEXT encoding dict(16), m_int
  // INTEGER)
  // This ensure the columns are returned in the correct order.
  for (auto index : std::vector<unsigned int>{1, 2, 3}) {
    bt_tble.create_table(index);

    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());

    RETCODE rc =
        SQLPrepare(hstmt,
                   const_cast<SQLWCHAR*>(Table_sqlprepare::sql_select_str.c_str()),
                   (SQLINTEGER)Table_sqlprepare::sql_select_str.length());
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    SQLSMALLINT numColumn = 0;
    rc = SQLNumResultCols(hstmt, &numColumn);
    SQLSMALLINT buffUsed = 0;
    std::vector<std::wstring> labels;
    for (SQLUSMALLINT i = 1; i < numColumn + 1; i++) {
      std::array<char, 1024> buff;
      rc = SQLColAttribute(
          hstmt, i, SQL_DESC_LABEL, &buff, (SQLSMALLINT)1024, &buffUsed, NULL);
      ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
      wchar_t* ppp = (wchar_t*)&buff;
      std::wstring label(ppp, ppp + buffUsed);
      labels.emplace_back(label);
    }
    ASSERT_TRUE(bt_tble.test_reference_values(index, labels));
  }
}

void insert_dbname(std::string& query, const std::string match_str) {
  std::string dbname = vm["dbname"].as<std::string>();

  static const std::regex matcher(match_str);
  query = std::regex_replace(query, matcher, dbname);
}

TEST(ODBCTests, Test15ts) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    std::wstring drop = L"drop table if exists T_DWB_01_NET_DATA_CA;";
    hstmt.allocate(dr_conn.get_connection());
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(drop.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    std::wstring create_sql =
        L"create table T_DWB_01_NET_DATA_CA "
        L"(EFFECTIVE_HOUR timestamp, EFFECTIVE_DATE "
        L"date);";

    rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(create_sql.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());
    std::string sql_command =
        "select  \"EFFECTIVE_HOUR\" "
        "from(select \"EFFECTIVE_HOUR\","
        "\"C1\","
        "case when \"C1\" is not null then \"C1\" else {ts '1899-12-28 "
        "00:00:00'} end as"
        " \"C2\","
        "case when \"C1\" is null then 0 else 1 end as"
        " \"C3\" from(select \"EFFECTIVE_HOUR\","
        "\"EFFECTIVE_HOUR\" as \"C1\" from "
        "\"DATABASENAME_ZZZ\".\"T_DWB_01_NET_DATA_CA\") as"
        " \"ITBL\" group by \"EFFECTIVE_HOUR\","
        " \"C1\") as \"ITBL\" order by \"ITBL\".\"C2\","
        "\"ITBL\".\"C3\" limit 501";
    insert_dbname(sql_command, "DATABASENAME_ZZZ");
    std::wstring xxx(sql_command.begin(), sql_command.end());
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(xxx.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);

    hstmt.allocate(dr_conn.get_connection());
    std::string sql_command =
        "select \"EFFECTIVE_DATE\" from("
        "select \"EFFECTIVE_DATE\","
        "\"C1\","
        "case when \"C1\" is not null then cast(\"C1\" as TIMESTAMP) else {"
        "ts '1899-12-28 00:00:00'} end as \"C2\","
        "case when \"C1\" is null then 0 else 1 end as "
        "\"C3\" from(select \"EFFECTIVE_DATE\","
        "\"EFFECTIVE_DATE\" as \"C1\" from "
        "\"DATABASENAME_ZZZ\".\"T_DWB_01_NET_DATA_CA\") as "
        "\"ITBL\" group by \"EFFECTIVE_DATE\","
        "\"C1\") as \"ITBL\" order by \"ITBL\".\"C2\","
        "\"ITBL\".\"C3\" limit 501";
    insert_dbname(sql_command, "DATABASENAME_ZZZ");
    std::wstring xxx(sql_command.begin(), sql_command.end());
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(xxx.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());

    std::string sql_command =
        "select \"EFFECTIVE_DATE\","
        "\"EFFECTIVE_HOUR\" from("
        "select \"EFFECTIVE_DATE\","
        "\"EFFECTIVE_HOUR\","
        "\"C1\","
        "\"C2\","
        "case when \"C1\" is not null then cast(\"C1\" as TIMESTAMP) else {"
        "ts '1899-12-28 00:00:00'} end as \"C3\","
        "case when \"C1\" is null then 0 else 1 end as \"C4\","
        "case when \"C2\" is not null then "
        "\"C2\" else {ts '1899-12-28 00:00:00'} end as \"C5\","
        "case when \"C2\" is null then 0 else 1 end as \"C6\" from("
        "select \"EFFECTIVE_DATE\","
        "\"EFFECTIVE_HOUR\","
        "\"EFFECTIVE_DATE\" as \"C1\","
        "\"EFFECTIVE_HOUR\" as \"C2\" from "
        "\"DATABASENAME_ZZZ\".\"T_DWB_01_NET_DATA_CA\") as "
        "\"ITBL\" group by \"EFFECTIVE_DATE\","
        "\"EFFECTIVE_HOUR\","
        "\"C1\","
        "\"C2\") as \"ITBL\" order by \"ITBL\".\"C3\","
        "\"ITBL\".\"C4\", \"ITBL\".\"C5\", \"ITBL\".\"C6\" limit 501";
    insert_dbname(sql_command, "DATABASENAME_ZZZ");
    std::wstring xxx(sql_command.begin(), sql_command.end());
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(xxx.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
}
TEST(ODBCTests, Test16_SQL_array_insert) {
  std::wstring connection_str = Driver_connection::default_connection_str;
  Driver_connection conn(connection_str);
  Table_types bt_tble(conn);
  bt_tble.create_table();
  bt_tble.load_data();
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(conn.get_connection());

    bt_tble.bind_param_array(hstmt, Param_type::input_output);

    RETCODE rc = SQLPrepare(
        hstmt, const_cast<SQLWCHAR*>(Table_types::param_insert_stm.c_str()), SQL_NTS);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    rc = SQLExecute(hstmt);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(conn.get_connection());
    std::wstring counter = L"select count(1) from table_types;";
    SQLINTEGER l_int = (std::numeric_limits<SQLINTEGER>::max)();
    RETCODE rc = SQLBindCol(hstmt, 1, SQL_C_LONG, &l_int, sizeof(l_int), 0);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
    rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(counter.c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
    rc = SQLFetch(hstmt);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
    ASSERT_EQ(l_int, 4);
  }
  {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(conn.get_connection());
    SQLUSMALLINT i = 1U;
    SQL_TIMESTAMP_STRUCT tm3;
    SQLLEN x3 = 0;
    RETCODE rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_TIMESTAMP, &tm3, sizeof(tm3), &x3);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

    SQL_TIMESTAMP_STRUCT tm9;
    SQLLEN x9 = 0;
    rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_TIMESTAMP, &tm9, sizeof(tm9), &x9);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

    std::wstring counter = L"select p_timestamp3, p_timestamp9 from table_types;";

    rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(counter.c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

    while (true) {
      rc = SQLFetch(hstmt);
      if (rc == SQL_NO_DATA_FOUND)
        break;
      if (rc != SQL_SUCCESS && rc != SQL_SUCCESS_WITH_INFO) {
        ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
      }
      ASSERT_EQ(tm9.fraction, bt_tble.ref_timestamp9_.fraction);
      ASSERT_EQ(tm9.year, bt_tble.ref_timestamp9_.year);
      ASSERT_EQ(tm9.day, bt_tble.ref_timestamp9_.day);
      ASSERT_EQ(tm9.hour, bt_tble.ref_timestamp9_.hour);
      ASSERT_EQ(tm3.fraction, bt_tble.ref_timestamp3_.fraction);
      ASSERT_EQ(tm3.year, bt_tble.ref_timestamp3_.year);
      ASSERT_EQ(tm3.day, bt_tble.ref_timestamp3_.day);
      ASSERT_EQ(tm3.hour, bt_tble.ref_timestamp3_.hour);
    }
  }
}
TEST(ODBCTests, Test17_cte) {
  Driver_connection dr_conn(Driver_connection::default_connection_str +
                            L";ALLOW_SQLPREPARE=true");
  Table_tt4 bt_tble(dr_conn);
  bt_tble.create_table();
  bt_tble.load_data();

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_cte_select =
      L"WITH \"cte_name\" AS (SELECT * FROM \"tt4\") SELECT * FROM \"cte_name\" "
      L"LIMIT 1";
  RETCODE rc = SQLPrepare(hstmt,
                          const_cast<SQLWCHAR*>(sql_cte_select.c_str()),
                          (SQLINTEGER)sql_cte_select.length());
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  SQLSMALLINT numColumn = 0;
  rc = SQLNumResultCols(hstmt, &numColumn);
  ASSERT_EQ(numColumn, 6);
  SQLSMALLINT buffUsed = 0;
  std::vector<std::wstring> labels;
  for (SQLUSMALLINT i = 1; i < numColumn + 1; i++) {
    std::wstring buff(1024, '\0');
    rc = SQLColAttribute(
        hstmt, i, SQL_DESC_LABEL, &buff[0], (SQLSMALLINT)1024, &buffUsed, NULL);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
    buff.resize(wcslen(buff.c_str()));
    labels.emplace_back(buff);
  }

  ASSERT_EQ(L"POINT", labels[0]);
  ASSERT_EQ(L"LINESTRING", labels[1]);
  ASSERT_EQ(L"POLYGON", labels[2]);
  ASSERT_EQ(L"MULTIPOLYGON", labels[3]);
  ASSERT_EQ(L"MULTIPOINT", labels[4]);
  ASSERT_EQ(L"MULTILINESTRING", labels[5]);
}

#if _WIN32
TEST(DISABLED_ODBCTests, run_config_dialog) {
  // Simply runs the configuaration dialog box - makes debugging and testing easier.
  // Should never run in batch.  Enable to test to run during development
  SQLConfigDataSource(
      GetDesktopWindow(), ODBC_CONFIG_DSN, L"HEAVYAIODBCDriver", L"DSN=DEFAULTDSN\0\0");
}
#endif
/* main module and arguments processing */
int main(int argc, char* argv[]) {
  ::testing::InitGoogleTest(&argc, argv);
  try {
    po::options_description desc("Allowed options for DSN configuration");

    // const std::string help_msg =
    //"odbc_test ["
    //"\t--host <database host for driver connections>\n"
    //"\t--port <database port for driver connections>\n"
    //"\t--dname <database name for driver connections>\n"
    //"\t--user <database user for driver connections>\n"
    //"\t--password <database password for driver connections>]\n\n"
    //"(pgm options will only have an impact on 'direct' driver connnections.\n"
    //"For DSN configuration see odbcad32.exe or .odbc.ini)\n";

    desc.add_options()("help", "help message");
    // Note the default config is for the db on forge.mapd.com
    desc.add_options()("host",
                       po::value<std::string>()->default_value("forge.mapd.com"),
                       "database host");
    desc.add_options()("port", po::value<int>()->default_value(9091), "database port");
    desc.add_options()(
        "dbname", po::value<std::string>()->default_value("mapd"), "database name");
    desc.add_options()(
        "user", po::value<std::string>()->default_value("mapd"), "database user");
    desc.add_options()("password",
                       po::value<std::string>()->default_value("HyperInteractive"),
                       "database user password");
    desc.add_options()("driver",
                       po::value<std::string>()->default_value("HEAVYAIODBCDriver"),
                       "database dll driver");
    desc.add_options()(
        "DSN", po::value<std::string>()->default_value("DEFAULTDSN"), "database DSN");

    po::parse_command_line(argc, argv, desc);

    po::store(po::parse_command_line(argc, argv, desc), vm);

    po::notify(vm);

    if (vm.count("help")) {
      std::cout << desc;
      return 0;
    }
    // convert to w strings if needed.
    std::wstring port = std::to_wstring(vm["port"].as<int>());

    std::string tmp = vm["host"].as<std::string>();
    std::wstring host(tmp.begin(), tmp.end());

    tmp = vm["dbname"].as<std::string>();
    std::wstring dbname(tmp.begin(), tmp.end());

    tmp = vm["user"].as<std::string>();
    std::wstring user(tmp.begin(), tmp.end());

    tmp = vm["password"].as<std::string>();
    std::wstring password(tmp.begin(), tmp.end());

    tmp = vm["driver"].as<std::string>();
    std::wstring driver(tmp.begin(), tmp.end());

    std::wstringstream driver_stream;
    driver_stream << L"DRIVER=" << driver << ";HOST=" << host << L";PORT=" << port
                  << L";Database=" << dbname << L";UID=" << user << L";PWD=" + password;

    Driver_connection::default_connection_str = driver_stream.str();

    tmp = vm["DSN"].as<std::string>();
    std::wstring dsn(tmp.begin(), tmp.end());
    DSN_connection::default_connection_str = dsn;

  } catch (const po::error& ex) {
    std::cerr << ex.what() << std::endl;
    return false;
  } catch (...) {
    std::cerr << "Exception thrown - Unidentified error detected." << std::endl;
    return false;
  }
  return RUN_ALL_TESTS();
}
