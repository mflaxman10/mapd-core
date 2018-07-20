#if MSVC
#include <Windows.h>
#endif
#include <sql.h>
#include <sqlext.h>
#include <sqltypes.h>
#include <array>
#include <exception>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include "glog/logging.h"
#include "gtest/gtest.h"

class Local_Handle;

std::string test_and_throw(std::string file_name,
                           unsigned int line_no,
                           Local_Handle& hndle,
                           RETCODE rc,
                           RETCODE ref_rc1,
                           RETCODE ref_rc2) throw(std::runtime_error);
std::string get_details(Local_Handle& hdle, SQLRETURN rc);
#define TEST_AND_THROW(rc, hndle, ref_rc1, ref_rc2) \
  test_and_throw(__FILE__, __LINE__, hndle, rc, ref_rc1, ref_rc2)

/**
 * Simple class to manage different ODBC handles and ensure
 * the SQLFreeHandle is called with the correct params.
 *
 * Note: the class can not be copied or assigned
 *
 * Note: Making this class a template was inappropriate
 * the underlying type for HANDLE_TYPE and PARENT_TYPE
 * is always void*
 */
// template <typename HANDLE_TYPE, typename PARENT_TYPE>
class Local_Handle {
 public:
  Local_Handle(unsigned int ref) : m_ref(ref), m_handle(nullptr) {}

  void allocate(void* p_handle) {
    TEST_AND_THROW(SQLAllocHandle(m_ref, p_handle, &m_handle),
                   *this,
                   SQL_SUCCESS,
                   SQL_SUCCESS_WITH_INFO);
  }

  operator void*() { return m_handle; }
  unsigned int get_ref() { return m_ref; }

  ~Local_Handle() {
    RETCODE rc = SQLFreeHandle(m_ref, m_handle);
    if (SQL_ERROR == rc) {
      std::cerr << "ERROR in handle free. Handle ref = [" << m_ref << "] rc = " << rc
                << std::endl;
    }
    m_handle = nullptr;
  }

 private:
  Local_Handle(const Local_Handle& rhs) = delete;
  Local_Handle& operator=(const Local_Handle&) = delete;
  unsigned int m_ref;
  void* m_handle;
};

/**
 * Simple wrapper function to test and throw when an invalid return code is detected
 */
std::string test_and_throw(std::string file_name,
                           unsigned int line_no,
                           Local_Handle& hndle,
                           RETCODE rc,
                           RETCODE ref_rc1,
                           RETCODE ref_rc2) throw(std::runtime_error) {
  if (rc == ref_rc1 || rc == ref_rc2) {
    if (rc == SQL_SUCCESS_WITH_INFO) {
      return get_details(hndle, rc);
    }
    return "";
  }
  std::stringstream err_msg;
  err_msg << "Error:" << file_name << ":" << std::to_string(line_no) << " recieved code ["
          << rc << "]. Expected [" << ref_rc1 << "] or [" << ref_rc2 << "]";
  switch (rc) {
    case SQL_INVALID_HANDLE:
      err_msg << "\n:Type[SQL_INVALID HANDLE]";
      break;
    case SQL_ERROR:
      err_msg << "\n:Type[SQL_ERROR]";
      break;
    case SQL_NO_DATA_FOUND:
      err_msg << "\n:Type[SQL_NO_DATA_FOUND]";
      break;
    default:
      err_msg << "\n:Type[UNKNOWN]";
      break;
  }

  err_msg << get_details(hndle, rc);
  std::runtime_error ex(err_msg.str());
  throw(ex);
}

std::string get_details(Local_Handle& hdle, SQLRETURN rc) {
  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  std::stringstream msg;
  SQLSMALLINT i = 1;
  SQLSMALLINT length;
  SQLINTEGER sqlcode;
  SQLSMALLINT htype = hdle.get_ref();
  while (SQLGetDiagRec(htype,
                       hdle,
                       i,
                       &sqlstate[0],
                       &sqlcode,
                       &buffer[0],
                       SQL_MAX_MESSAGE_LENGTH + 1,
                       &length) == SQL_SUCCESS) {
    msg << "SQLSTATE: " << &sqlstate[0] << "\nNative Error Code:" << sqlcode
        << "\ndetails:" << &buffer[0] << "\n";
    i++;
  }
  std::cout << msg.str() << std::endl;
  return msg.str();
}

/*
 * Class to manage odbc connections as RAII
 *
 * The class has a pure virtual destructor and
 * should only be used as a super class
 *
 * For simplicty in what is a piece of test frame work
 * the classes allows child classes to access its
 * member variables
 *
 * Note: the class can not be copied or assigned
 */
class L_connection {
 public:
  virtual ~L_connection() {
    if (SQL_SUCCESS != SQLDisconnect(m_hdbc))
      std::cerr << "ERROR in closing Database connection";
  }
  HDBC get_connection() { return static_cast<HDBC>(m_hdbc); }

 protected:
  explicit L_connection() : m_henv(SQL_HANDLE_ENV), m_hdbc(SQL_HANDLE_DBC) {
    m_henv.allocate(SQL_NULL_HANDLE);
    TEST_AND_THROW(
        SQLSetEnvAttr(
            m_henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER),
        m_henv,
        SQL_SUCCESS,
        SQL_SUCCESS_WITH_INFO);
    m_hdbc.allocate(m_henv);
  }

  Local_Handle m_henv;
  Local_Handle m_hdbc;

 private:
  L_connection(const L_connection& rhs) = delete;
  L_connection& operator=(const L_connection&) = delete;
};

/*
 * Sub classes of L_connect, specialising the
 * ODBC connection method
 */
class DSN_connection : public L_connection {
 public:
  static std::wstring default_connection_str;
  DSN_connection(std::wstring data_source_name) : L_connection() {
    TEST_AND_THROW(SQLConnect(m_hdbc,
                              const_cast<SQLWCHAR*>(data_source_name.c_str()),
                              SQL_NTS,
                              NULL,
                              0,
                              NULL,
                              0),
                   m_hdbc,
                   SQL_SUCCESS,
                   SQL_SUCCESS_WITH_INFO);
  }
};
std::wstring DSN_connection::default_connection_str = L"Mapd";
// std::wstring DSN_connection::default_connection_str = L"PostgreSQL35W";

class Driver_connection : public L_connection {
 public:
  static std::wstring default_connection_str;
  Driver_connection(std::wstring data_source_name) : L_connection() {
    TEST_AND_THROW(SQLDriverConnect(m_hdbc,
                                    nullptr,
                                    const_cast<SQLWCHAR*>(data_source_name.c_str()),
                                    SQL_NTS,
                                    NULL,
                                    SQL_NTS,
                                    NULL,
                                    SQL_DRIVER_COMPLETE),
                   m_hdbc,
                   SQL_SUCCESS,
                   SQL_SUCCESS_WITH_INFO);
  }
};

// L"DRIVER=MapDDriver;HOST=kali.mapd.com;PORT=9091;Database=mapd;UID=mapd;PWD=HyperInteractive"
std::wstring Driver_connection::default_connection_str =
    L"DRIVER=MapDDriver;HOST=kali.mapd.com;PORT=9091;Database=mapd;UID=mapd;PWD="
    L"HyperInteractive";

enum class Param_type : SQLSMALLINT {
  input = SQL_PARAM_INPUT,
  output = SQL_PARAM_OUTPUT
};

// Utility class to initalise and bind
// the variables for table.
// Used in several tests
struct Base_tble_2 {
  explicit Base_tble_2() {}

  void create_table(L_connection& dr_conn) {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());

    std::wstring sql_statment = L"drop table if exists tt2";
    RETCODE rc =
        SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

    sql_statment =
        L"create table tt2 (p_smallint SMALLINT, p_int INTEGER, p_big BIGINT, p_real "
        L"REAL, p_double DOUBLE)";
    rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }

  void load_data(L_connection& dr_conn) {
    Local_Handle hstmt(SQL_HANDLE_STMT);
    hstmt.allocate(dr_conn.get_connection());

    std::wstringstream ss;
    ss << L"insert into tt2 values (" << m_small_int << "," << m_int << "," << m_big_int
       << "," << m_real << "," << m_double << ")";

    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }

  void zero_data() {
    m_small_int = 0;
    m_int = 0;
    m_big_int = 0;
    m_real = 0;
    m_double = 0;
  }

  bool tst_max() {
    float float_err = (std::fabs(m_real - (std::numeric_limits<SQLREAL>::max)())) /
                      (std::numeric_limits<SQLREAL>::max)();
    constexpr float float_acceptable_err = 0.0002F;
    double double_err = (std::fabs(m_double - (std::numeric_limits<SQLDOUBLE>::max)())) /
                        (std::numeric_limits<SQLDOUBLE>::max)();
    constexpr double double_acceptable_err = 0.0002;

    if (m_small_int == (std::numeric_limits<SQLSMALLINT>::max)() &&
        m_int == (std::numeric_limits<SQLINTEGER>::max)() &&
        m_big_int == (std::numeric_limits<SQLBIGINT>::max)() &&
        float_err <= float_acceptable_err && double_err <= double_acceptable_err) {
      return true;
    }
    std::cerr << "ERROR in cmp:"
              << "\n\t" << m_small_int << ":" << (std::numeric_limits<SQLSMALLINT>::max)()
              << "\n\t" << m_int << ":" << (std::numeric_limits<SQLINTEGER>::max)()
              << "\n\t" << m_big_int << ":" << (std::numeric_limits<SQLBIGINT>::max)()
              << "\n\t" << m_real << ":" << (std::numeric_limits<SQLREAL>::max)()
              << "\n\t" << m_double << ":" << (std::numeric_limits<SQLDOUBLE>::max)()
              << std::endl;

    return false;
  }
  void max_data() {
    // Note Windows may define a max macro. Extra () prevent macro expansion.
    m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
    m_int = (std::numeric_limits<SQLINTEGER>::max)();
    m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
    m_real = (std::numeric_limits<SQLREAL>::max)();

    m_double = (std::numeric_limits<SQLDOUBLE>::max)();
  }

  void min_data() {
    // Note Windows may define a max macro. Extra () prevent macro expansion.
    m_small_int = (std::numeric_limits<SQLSMALLINT>::min)();
    m_int = (std::numeric_limits<SQLINTEGER>::min)();
    m_big_int = (std::numeric_limits<SQLBIGINT>::min)();
    m_real = (std::numeric_limits<SQLREAL>::min)();
    m_double = (std::numeric_limits<SQLDOUBLE>::min)();
  }

  void bind_param(Local_Handle& hstmt, Param_type param_type) {
    SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);

    RETCODE rc = SQLBindParameter(hstmt,
                                  1,
                                  p_type,
                                  SQL_C_SSHORT,
                                  SQL_SMALLINT,
                                  0,
                                  0,
                                  &m_small_int,
                                  sizeof(m_small_int),
                                  0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindParameter(
        hstmt, 2, p_type, SQL_C_SLONG, SQL_INTEGER, 0, 0, &m_int, sizeof(m_int), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindParameter(hstmt,
                          3,
                          p_type,
                          SQL_C_SBIGINT,
                          SQL_BIGINT,
                          0,
                          0,
                          &m_big_int,
                          sizeof(m_big_int),
                          0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindParameter(
        hstmt, 4, p_type, SQL_C_FLOAT, SQL_REAL, 0, 0, &m_real, sizeof(m_real), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindParameter(
        hstmt, 5, p_type, SQL_C_DOUBLE, SQL_DOUBLE, 0, 0, &m_double, sizeof(m_double), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
  void bind_col(Local_Handle& hstmt) {
    RETCODE rc = SQLBindCol(hstmt, 1, SQL_C_SSHORT, &m_small_int, sizeof(m_small_int), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindCol(hstmt, 2, SQL_C_SLONG, &m_int, sizeof(m_int), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindCol(hstmt, 3, SQL_C_SBIGINT, &m_big_int, sizeof(m_big_int), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindCol(hstmt, 4, SQL_C_FLOAT, &m_real, sizeof(m_real), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

    rc = SQLBindCol(hstmt, 5, SQL_C_DOUBLE, &m_double, sizeof(m_double), 0);
    ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }

  // Note Windows may define a max macro. Extra () prevent macro expansion.
  SQLSMALLINT m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  SQLINTEGER m_int = (std::numeric_limits<SQLINTEGER>::max)();
  SQLBIGINT m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
  // SQLREAL m_real = (std::numeric_limits<SQLREAL>::max)();
  SQLDOUBLE m_double = (std::numeric_limits<SQLDOUBLE>::max)();
  // SQLREAL m_real = 3.40282002e+38F;
  SQLREAL m_real = 3.402823e+38F;
};

TEST(ODBCTests, Test0_table_priv) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Base_tble_2 bt_tble;
  bt_tble.create_table(dr_conn);

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  RETCODE rc =
      SQLTablePrivileges(hstmt, NULL, 0, NULL, 0, const_cast<SQLWCHAR*>(L"tt2"), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> catalog;
  SQLLEN return_bytes;
  rc = SQLBindCol(hstmt, 1, SQL_C_CHAR, &catalog[0], catalog.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> schema;
  rc = SQLBindCol(hstmt, 2, SQL_C_CHAR, &schema[0], schema.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> grantor;
  rc = SQLBindCol(hstmt, 3, SQL_C_CHAR, &grantor[0], grantor.size(), &return_bytes);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));

  std::array<SQLCHAR, 128 + 1> tablename;
  rc = SQLBindCol(hstmt, 4, SQL_C_CHAR, &tablename[0], tablename.size(), &return_bytes);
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

  while (true) {
    rc = SQLFetch(hstmt);
    if (rc == SQL_NO_DATA)
      break;
    else
      ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  }
}

/*
 * Start of test functions ****
 *
 *  SQLConnect Test
 */
TEST(ODBCTests, Test1_connection) {
  /* In testing ODBC connection using SQLConnect */

  /* As this is a test of the connection the function does not
     use any of the L_Connection classes */
  HENV henv = SQL_NULL_HENV;

  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // sets odbc version 3 value into henv
  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  SQLWCHAR* dsn_name =
      const_cast<SQLWCHAR*>(DSN_connection::default_connection_str.c_str());

  rc = SQLConnect(hdbc, dsn_name, SQL_NTS, NULL, 0, NULL, 0);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLDisconnect(hdbc);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
}

/*
 *  SQLDriverConnect Test
 */
TEST(ODBCTests, Test2_driver_connection) {
  /* As this is a test of the connection the function does not
  use any of the L_Connection classes */

  // Allocate henv
  HENV henv = SQL_NULL_HENV;
  RETCODE rc = SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // Sets odbc version (3) into henv
  rc = SQLSetEnvAttr(
      henv, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, SQL_IS_UINTEGER);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // Allocate hdbc based on henv
  HDBC hdbc = SQL_NULL_HDBC;
  rc = SQLAllocHandle(SQL_HANDLE_DBC, henv, &hdbc);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // Sets timeout into hdbc
  SQLSetConnectAttr(hdbc, SQL_LOGIN_TIMEOUT, (SQLPOINTER)5, 0);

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

  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLDisconnect(hdbc);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  SQLFreeHandle(SQL_HANDLE_DBC, hdbc);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  SQLFreeHandle(SQL_HANDLE_ENV, henv);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
}

// Utility function for SQLGetInfo (version) test that
// pulls the version information from the data structure
// supplied by ODBC.
//
// The version is returned as a series of null terminated
// strings within an array.
//
// This function loops over the array
// storing each string (minus the null terminaor) into a
// stringstream.  The std::string of the stringstream is returned.
//
// Note: the function needs to be template as it uses std::array as
// parameter and the siz of std::array must be defined at compile time
template <std::size_t SIZE>
std::string extract_version_str(std::array<char, SIZE>& v_string) {
  std::stringstream buf;

  // set new_p in the for loop so I can use auto
  // Note the increament/loop advance is in the body of the loop
  for (auto new_p = v_string.begin(), p = v_string.begin(), e = v_string.end(); p != e;) {
    // stick the first null terminated string into the stringstream
    buf << &p[0];
    // There may be a bunch of nulls at the end of the version  in which case set p to e
    // and exit the loop (new_p == p) or find my have returned end() in whiich case we
    // don't want to go past the end so set p to e (new_p = e) or new_p is a valid pointer
    // to the null at the end of the string set p to new_p + 1 to point o the next string
    p = ((new_p = std::find(p, e, '\0')) == p || new_p == e) ? e : new_p + 1;
  }
  return buf.str();
}

/*
 * SQLGetInfo test - gets version information
 */
TEST(ODBCTests, Test3_odbc_version) {
  DSN_connection conn(DSN_connection::default_connection_str);
  constexpr SQLSMALLINT v_string_size = 30;
  std::array<char, v_string_size> v1_string;

  // TODO get the reference copy of the version
  // Don't want to be changing this test every time
  // the version changes!

  std::string version("03.80.0000");
  // Check SQL_ODBC_VER
  RETCODE rc = SQLGetInfo(
      conn.get_connection(), SQL_ODBC_VER, &v1_string[0], v_string_size, nullptr);
  ASSERT_EQ(rc, SQL_SUCCESS);

  std::string working_version = extract_version_str<v_string_size>(v1_string);
  ASSERT_EQ(version, working_version);

  // Check SQL_DRIVER_ODBC_VER
  version = "03.80";
  std::array<char, 30> v2_string;
  rc =
      SQLGetInfo(conn.get_connection(), SQL_DRIVER_ODBC_VER, &v2_string[0], 100, nullptr);
  ASSERT_EQ(rc, SQL_SUCCESS);

  working_version = extract_version_str<v_string_size>(v2_string);
  ASSERT_EQ(version, working_version);
}

// Utility for test 4.  Checks that the supplied functions ids
// are avaliable.
void supported_function(HDBC hdbc, SQLUSMALLINT funcId) {
  SQLUSMALLINT supported = 0;
  RETCODE rc = SQLGetFunctions(hdbc, funcId, &supported);
  EXPECT_EQ(rc, SQL_SUCCESS);
  EXPECT_EQ(supported, SQL_TRUE);
}

/*
 * SQLGetFunctions test
 */
TEST(ODBCTests, Test4_properties) {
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
 * SQLExecDirect test to
 *     Create a table,
 *     Populate the table with a row
 *     Drop the table
 */

TEST(ODBCTests, Test5_tble_polpulate) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  // Drop the table
  std::wstring sqlStatment(L"drop table if exists tt1;");
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // create the table
  sqlStatment =
      L"create table tt1 (p_bool BOOLEAN, p_smallint SMALLINT, p_int INTEGER, p_big "
      L"BIGINT, p_numeric NUMERIC(10,3), "
      L"p_real REAL, p_double DOUBLE)";
  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  sqlStatment =
      L"insert into tt1 values ('T', 32768, 2147483647, -10, 1234567.8 ,1e-10, 24)";
  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  // Drop the table
  sqlStatment = L"drop table tt1";
  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
}

/*
 * SQLBindParameter and SQLPrepare test to
 *     Create a table,
 *     Populate the table with a row
 *     Drop the table
 * Note test just for return codes does not validate data inserted.
 */
TEST(ODBCTests, Test6_parameter_populate) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  // Bind input variables with values
  Base_tble_2 bt_tble;
  bt_tble.create_table(dr_conn);

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  bt_tble.bind_param(hstmt, Param_type::input);

  std::wstring sqlStatment = L"insert into tt2 values (?, ?, ?, ?, ?)";
  RETCODE rc = SQLPrepare(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  // Load the table
  rc = SQLExecute(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  rc = SQLFreeStmt(hstmt, SQL_UNBIND);

  // drop tt1
  sqlStatment = L"drop table tt2";
  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
}

/*
 * SQLSelect, SQLBindParameter and SQLPrepare test to
 *     Create a table,
 *     Populate the table with a row - via a direct execute
 *     Retrieve the values via a bind and test them,
 *     Drop the table
 */

TEST(ODBCTests, Test7_simple_insert_select) {
  Driver_connection dr_conn(Driver_connection::default_connection_str);

  Base_tble_2 bt_tble;
  bt_tble.create_table(dr_conn);
  bt_tble.load_data(dr_conn);
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  bt_tble.bind_col(hstmt);
  bt_tble.zero_data();

  std::wstring sql_statement = L"select * from tt2";
  RETCODE rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statement.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  ASSERT_TRUE(bt_tble.tst_max());
}

/*
 * SQLSelect, SQLBindParameter and SQLPrepare test to
 *     Create a table,
 *     Populate the table with a row using a bind
 *     Retrieve the values and test them using a bind,
 *     Drop the table
 */

TEST(ODBCTests, Test8_load_bindp_fetch_bindc) {
  DSN_connection dr_conn(DSN_connection::default_connection_str);

  Base_tble_2 bt_tble;
  bt_tble.create_table(dr_conn);

  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  bt_tble.bind_param(hstmt, Param_type::input);

  std::wstring sqlStatment = L"insert into tt2 values (?, ?, ?, ?, ?)";
  RETCODE rc = SQLPrepare(hstmt, const_cast<SQLWCHAR*>(sqlStatment.c_str()), SQL_NTS);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  // Load the table
  rc = SQLExecute(hstmt);
  ASSERT_NO_THROW(TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO));
  rc = SQLFreeStmt(hstmt, SQL_UNBIND);
  bt_tble.bind_col(hstmt);
  bt_tble.zero_data();

  std::wstring sql_statement = L"select * from tt2";
  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statement.c_str()), SQL_NTS);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);

  rc = SQLFetch(hstmt);
  ASSERT_TRUE(rc == SQL_SUCCESS || rc == SQL_SUCCESS_WITH_INFO);
  ASSERT_TRUE(bt_tble.tst_max());
}

int main(int argc, char* argv[]) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
