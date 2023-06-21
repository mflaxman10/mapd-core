#include "pch.h"

#include <boost/algorithm/string.hpp>
#include <boost/core/ignore_unused.hpp>
#include <boost/math/special_functions/next.hpp>
#include <boost/math/special_functions/relative_difference.hpp>
#include "base_tble.h"

using boost::math::float_next;
using boost::math::float_prior;

std::wstring temporal_converter(const SQL_DATE_STRUCT& sds) {
  return std::to_wstring(sds.year) + L"-" + std::to_wstring(sds.month) + L"-" +
         std::to_wstring(sds.day);
}
std::wstring temporal_converter(const SQL_TIME_STRUCT& sts) {
  return std::to_wstring(sts.hour) + L":" + std::to_wstring(sts.minute) + L":" +
         std::to_wstring(sts.second);
}

std::wstring temporal_converter(SQL_TIMESTAMP_STRUCT stss) {
  // Simple function to convert an SQL time stamp with  a fractional component
  // as a number of nano seconds (depending on the precision
  // into a string with the sub seconds as a decimal.

  std::wstringstream wss;
  double ff = (double)stss.fraction / pow(10, 9);
  wss << std::setprecision(9) << std::fixed << ff;
  std::wstring fraction = wss.str().substr(2);
  return std::to_wstring(stss.year) + L"-" + std::to_wstring(stss.month) + L"-" +
         std::to_wstring(stss.day) + L" " + std::to_wstring(stss.hour) + L":" +
         std::to_wstring(stss.minute) + L":" + std::to_wstring(stss.second) + L"." +
         fraction;
}

Base_tble::~Base_tble() {}

Table_tt1::Table_tt1(L_connection& conn)
    : Base_tble(std::string("tt_1")), dr_conn(conn) {}
const std::wstring Table_tt1::param_insert_stm =
    L"insert into tt_1(P_string, m_int) values (?, ?)";
const std::wstring Table_tt1::sql_select = L"select * from tt_1 limit 0,100\r";
void Table_tt1::create_table() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_statment = L"drop table if exists tt_1";
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  sql_statment = L"create table tt_1 (P_string TEXT encoding dict(16), m_int INTEGER)";

  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt1::load_data() {
  load_data(1);
}

bool Table_tt1::test_reference_values() {
  std::array<char, 1024> reference_value1;
  reference_value1.fill('X');
  reference_value1[5] = '\'';
  reference_value1[10] = '\n';
  reference_value1[1023] = '\0';
  std::array<char, 1024> reference_value2;
  reference_value2.fill(' ');
  reference_value2[0] = 'P';
  reference_value2[1] = 'e';
  reference_value2[2] = 't';
  reference_value2[3] = 'e';
  reference_value2[4] = 'r';
  reference_value2[5] = '\0';

  if (m_int == (std::numeric_limits<SQLINTEGER>::max)() &&
      (m_output_buffer == reference_value2 || m_output_buffer == reference_value1)) {
    return true;
  }
  return false;
}

void Table_tt1::zero_bind_data() {
  m_output_buffer.fill(' ');
  m_int = 0;
}

void Table_tt1::max_bind_data() {
  m_output_buffer.fill('X');
  size_t x1 = m_output_buffer.size();
  m_output_buffer[x1 - 1] = '\0';
  m_int = (std::numeric_limits<SQLINTEGER>::max)();
}
void Table_tt1::add_special_char_to_text() {
  // a single quote
  m_output_buffer[5] = 0x27;
  // a line feed
  m_output_buffer[10] = 0xA;
}
void Table_tt1::min_bind_data() {
  std::copy(m_label.begin(), m_label.end(), m_output_buffer.data());
}

void Table_tt1::bind_param(Local_Handle& hstmt, Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;
  SQLLEN* xxx = new (SQLLEN);
  *xxx = 560;
  RETCODE rc = SQLBindParameter(hstmt,
                                i++,
                                p_type,
                                SQL_C_CHAR,
                                SQL_VARCHAR,
                                0,
                                0,
                                &m_output_buffer[0],
                                12,  // m_output_buffer.size(),
                                0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_LONG,
                        SQL_INTEGER,
                        0,
                        0,
                        &m_int,
                        sizeof(m_int),  // m_output_buffer.size(),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt1::bind_col(Local_Handle& hstmt) {
  SQLSMALLINT i = 1;
  RETCODE rc =
      SQLBindCol(hstmt, i++, SQL_C_CHAR, &m_output_buffer[0], m_output_buffer.size(), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindCol(hstmt, i++, SQL_C_LONG, &m_int, sizeof(int), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt1::load_data(int num_rows) {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  for (int lint = 0; lint < num_rows; ++lint) {
    std::wstringstream ss;
    ss << L"insert into tt_1 values ('" << std::wstring(m_label.begin(), m_label.end())
       << L"'," << m_int << L")";
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }
}
bool Table_tt1::test_max_values() {
  return true;
}
// tt2
void min_decimal(std::array<SQLDECIMAL, 11>& decimal) {
  decimal[0] = '0';
  decimal[1] = '0';
  decimal[2] = '0';
  decimal[3] = '0';
  decimal[4] = '0';
  decimal[5] = '0';
  decimal[6] = '0';
  decimal[7] = '0';
  decimal[8] = '\0';
}
void max_decimal(std::array<SQLDECIMAL, 11>& decimal) {
  decimal[0] = '9';
  decimal[1] = '9';
  decimal[2] = '9';
  decimal[3] = '.';
  decimal[4] = '9';
  decimal[5] = '9';
  decimal[6] = '9';
  decimal[7] = '9';
  decimal[8] = '\0';
}

Table_tt2::Table_tt2(L_connection& conn) : Base_tble(std::string("tt_2")), dr_conn(conn) {
  max_decimal(decimal_);
}

const std::wstring Table_tt2::param_insert_stm =
    L"insert into tt_2 values (?, ?, ?, ?, ?, ?)";
const std::wstring Table_tt2::sql_select = L"select * from tt_2";

void Table_tt2::create_table() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_statment = L"drop table if exists tt_2";
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  sql_statment =
      L"create table tt_2 (p_smallint SMALLINT, p_decimal DECIMAL(10,6), p_int INTEGER, "
      L"p_big BIGINT,"
      L"p_real REAL, p_double DOUBLE)";

  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt2::load_data(int num_rows) {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  // decimal is an std::array of unsigned char.  The strings is null terminated.
  std::wstring dec(decimal_.begin(),
                   std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  for (int lint = 0; lint < num_rows; ++lint) {
    std::wstringstream ss;
    ss << L"insert into tt_2 values (" << m_small_int << "," << dec << "," << lint << ","
       << m_big_int << "," << m_real << "," << m_double << ")";
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }
}

void Table_tt2::load_data() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  // decimal is an std::array of unsigned char.  The strings is null terminated.
  std::wstring dec(decimal_.begin(),
                   std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  std::wstringstream ss;
  ss << L"insert into tt_2 values (" << m_small_int << "," << dec << "," << m_int << ","
     << m_big_int << "," << m_real << "," << m_double << ")";

  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt2::zero_bind_data() {
  m_small_int = 0;
  m_int = 0;
  m_big_int = 0;
  m_real = 0;
  m_double = 0;
  min_decimal(decimal_);
}
bool Table_tt2::test_reference_values() {
  return test_max_values();
}

bool Table_tt2::test_max_values() {
  float float_err = (std::fabs(m_real - (std::numeric_limits<SQLREAL>::max)())) /
                    (std::numeric_limits<SQLREAL>::max)();
  constexpr float float_acceptable_err = 0.0002F;
  double double_err = (std::fabs(m_double - (std::numeric_limits<SQLDOUBLE>::max)())) /
                      (std::numeric_limits<SQLDOUBLE>::max)();
  constexpr double double_acceptable_err = 0.0002;
  std::string dec(decimal_.begin(),
                  std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  if (m_small_int == (std::numeric_limits<SQLSMALLINT>::max)() && dec == "999.9999" &&
      m_int == (std::numeric_limits<SQLINTEGER>::max)() &&
      m_big_int == (std::numeric_limits<SQLBIGINT>::max)() &&
      float_err <= float_acceptable_err && double_err <= double_acceptable_err) {
    return true;
  }
  std::cerr << "ERROR in cmp:"
            << "\n\t" << m_small_int << ":" << (std::numeric_limits<SQLSMALLINT>::max)()
            << "\n\t" << dec << ":999.99999"
            << "\n\t" << m_int << ":" << (std::numeric_limits<SQLINTEGER>::max)()
            << "\n\t" << m_big_int << ":" << (std::numeric_limits<SQLBIGINT>::max)()
            << "\n\t" << m_real << ":" << (std::numeric_limits<SQLREAL>::max)() << "\n\t"
            << m_double << ":" << (std::numeric_limits<SQLDOUBLE>::max)() << std::endl;

  return false;
}

void Table_tt2::max_bind_data() {
  // Note Windows may define a max macro. Extra () prevent macro expansion.
  m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  max_decimal(decimal_);
  m_int = (std::numeric_limits<SQLINTEGER>::max)();
  m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
  m_real = (std::numeric_limits<SQLREAL>::max)();
  m_double = (std::numeric_limits<SQLDOUBLE>::max)();
}

bool Table_tt2::test_min_values() {
  float float_err = (std::fabs(m_real - (std::numeric_limits<SQLREAL>::min)())) /
                    (std::numeric_limits<SQLREAL>::min)();
  constexpr float float_acceptable_err = 0.0002F;
  double double_err = (std::fabs(m_double - (std::numeric_limits<SQLDOUBLE>::min)())) /
                      (std::numeric_limits<SQLDOUBLE>::min)();
  constexpr double double_acceptable_err = 0.0002;

  std::string dec(decimal_.begin(),
                  std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  if (m_small_int == ((std::numeric_limits<SQLSMALLINT>::min)() + 1) && dec == "0" &&
      m_int == ((std::numeric_limits<SQLINTEGER>::min)() + 1) &&
      m_big_int == ((std::numeric_limits<SQLBIGINT>::min)() + 1) &&
      float_err <= float_acceptable_err && double_err <= double_acceptable_err) {
    return true;
  }
  std::cerr << "ERROR in cmp:"
            << "\n\t" << m_small_int << ":" << (std::numeric_limits<SQLSMALLINT>::min)()
            << "\n\t" << dec << ":0"
            << "\n\t" << m_int << ":" << (std::numeric_limits<SQLINTEGER>::min)()
            << "\n\t" << m_big_int << ":" << (std::numeric_limits<SQLBIGINT>::min)()
            << "\n\t" << m_real << ":" << (std::numeric_limits<SQLREAL>::min)() << "\n\t"
            << m_double << ":" << (std::numeric_limits<SQLDOUBLE>::min)() << std::endl;

  return false;
}

void Table_tt2::min_bind_data() {
  // Note Windows may define a max macro. Extra () prevent macro expansion.
  m_small_int = (std::numeric_limits<SQLSMALLINT>::min)() + 1;
  min_decimal(decimal_);
  m_int = (std::numeric_limits<SQLINTEGER>::min)() + 1;
  m_big_int = (std::numeric_limits<SQLBIGINT>::min)() + 1;
  m_real = (std::numeric_limits<SQLREAL>::min)();
  m_real = boost::math::float_next(m_real);
  m_double = (std::numeric_limits<SQLDOUBLE>::min)();
  m_double = boost::math::float_next(m_double);
}

void Table_tt2::bind_param(Local_Handle& hstmt, Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;
  RETCODE rc = SQLBindParameter(hstmt,
                                i++,
                                p_type,
                                SQL_C_SSHORT,
                                SQL_SMALLINT,
                                0,
                                0,
                                &m_small_int,
                                sizeof(SQLSMALLINT),
                                0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_CHAR, SQL_DOUBLE, 0, 0, &decimal_, 11, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_SLONG, SQL_INTEGER, 0, 0, &m_int, sizeof(SQLINTEGER), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_SBIGINT,
                        SQL_BIGINT,
                        0,
                        0,
                        &m_big_int,
                        sizeof(SQLBIGINT),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_FLOAT, SQL_REAL, 0, 0, &m_real, sizeof(SQLREAL), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_DOUBLE,
                        SQL_DOUBLE,
                        0,
                        0,
                        &m_double,
                        sizeof(SQLDOUBLE),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt2::bind_col(Local_Handle& hstmt) {
  SQLSMALLINT i = 1;
  RETCODE rc = SQLBindCol(hstmt, i++, SQL_C_SSHORT, &m_small_int, sizeof(SQLSMALLINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_CHAR, &decimal_, 10, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_SLONG, &m_int, sizeof(SQLINTEGER), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_SBIGINT, &m_big_int, sizeof(SQLBIGINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_FLOAT, &m_real, sizeof(SQLREAL), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_DOUBLE, &m_double, sizeof(SQLDOUBLE), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

/***********************/

Table_tt3::Table_tt3(L_connection& conn) : Base_tble(std::string("tt3")), dr_conn(conn) {}

const std::wstring Table_tt3::param_insert_stm = L"insert into tt3 values (?, ?, ?)";
const std::wstring Table_tt3::sql_select = L"select * from tt3";
const std::wstring Table_tt3::sql_select_year_fn = L"select year(tm3) from tt3";

void Table_tt3::create_table() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_statment = L"drop table if exists tt3";
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  // sql_statment = L"create table tt3 (tm TIMESTAMP(6))";
  sql_statment = L"create table tt3 (tm3 TIMESTAMP(3),tm6 TIMESTAMP(6),tm9 TIMESTAMP(9))";

  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt3::load_data() { /* loads via col bind */
}

void Table_tt3::zero_bind_data() {
  m_tm3 = {1066, 0, 0, 0, 0, 0, 0};
  m_tm6 = {1066, 0, 0, 0, 0, 0, 0};
  m_tm9 = {1066, 0, 0, 0, 0, 0, 0};
}

bool tm_cmp(const SQL_TIMESTAMP_STRUCT& tm1, const SQL_TIMESTAMP_STRUCT& tm2) {
  if (tm1.day == tm2.day && tm1.fraction == tm2.fraction && tm1.year == tm2.year &&
      tm1.month == tm2.month && tm1.hour == tm2.hour && tm1.minute == tm2.minute &&
      tm1.second == tm2.second) {
    return true;
  }
  std::cerr << "time compare failed:\n";
  std::cerr << "Year = \t" << tm1.year << ":" << tm2.year << "\n"
            << "Mnth = \t" << tm1.month << ":" << tm2.month << "\n"
            << "day  = \t" << tm1.day << ":" << tm2.day << "\n"
            << "Hour = \t" << tm1.hour << ":" << tm2.hour << "\n"
            << "Min  = \t" << tm1.minute << ":" << tm2.minute << "\n"
            << "Sec  = \t" << tm1.second << ":" << tm2.second << "\n"
            << "Frac = \t" << tm1.fraction << ":" << tm2.fraction << "\n";
  std::cerr << "****** END time compare REPORT *****\n";
  return false;
}
bool Table_tt3::test_reference_values() {
  if (tm_cmp(m_tm3, ref_tm3) && tm_cmp(m_tm6, ref_tm6) && tm_cmp(m_tm9, ref_tm9))
    return true;
  return false;
}

bool Table_tt3::test_max_values() {
  return false;
}

void Table_tt3::max_bind_data() {}

void Table_tt3::min_bind_data() {}

void Table_tt3::bind_param(Local_Handle& hstmt, Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;

  // RETCODE rc = SQLBindParameter(hstmt, i++, p_type,  SQL_C_SSHORT,
  // SQL_SMALLINT,  0,
  // 0,   &m_small_int,  sizeof(m_small_int), 0);  TEST_AND_THROW(rc, hstmt,
  // SQL_SUCCESS,
  // SQL_SUCCESS_WITH_INFO);
  SWORD sqltype, scale, nullable;
  SQLULEN precis;

  RETCODE rc = SQLDescribeParam(hstmt, i, &sqltype, &precis, &scale, &nullable);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        precis,
                        9,
                        &m_tm3,
                        sizeof(m_tm3),
                        &m_x);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLDescribeParam(hstmt, i, &sqltype, &precis, &scale, &nullable);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        precis,
                        9,
                        &m_tm6,
                        sizeof(m_tm6),
                        &m_x);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLDescribeParam(hstmt, i, &sqltype, &precis, &scale, &nullable);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        precis,
                        9,
                        &m_tm9,
                        sizeof(m_tm9),
                        &m_x);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt3::bind_col(Local_Handle& hstmt) {
  SQLSMALLINT i = 1;
  // RETCODE rc = SQLBindCol(hstmt, i++, SQL_C_SSHORT, &m_small_int,
  // sizeof(m_small_int),
  // 0);  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  RETCODE rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_TIMESTAMP, &m_tm3, sizeof(m_tm3), &m_x);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_TIMESTAMP, &m_tm6, sizeof(m_tm6), &m_x);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_TIMESTAMP, &m_tm9, sizeof(m_tm9), &m_x);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

/***********************/

// tt2 with quoted identifier (exactly parallels code above)

Table_tt2_with_quoted_identifier::Table_tt2_with_quoted_identifier(L_connection& conn)
    : Base_tble(std::string("\"tt 2\"")), dr_conn(conn) {
  max_decimal(decimal_);
}

const std::wstring Table_tt2_with_quoted_identifier::param_insert_stm =
    L"insert into \"tt 2\" values (?, ?, ?, ?, ?, ?)";
const std::wstring Table_tt2_with_quoted_identifier::sql_select =
    L"select * from \"tt 2\"";

void Table_tt2_with_quoted_identifier::create_table() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_statment = L"drop table if exists \"tt 2\"";
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  sql_statment =
      L"create table \"tt 2\" (p_smallint SMALLINT, p_decimal DECIMAL(10,6), p_int "
      L"INTEGER, "
      L"p_big BIGINT,"
      L"p_real REAL, p_double DOUBLE)";

  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt2_with_quoted_identifier::load_data(int num_rows) {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  // decimal is an std::array of unsigned char.  The strings is null terminated.
  std::wstring dec(decimal_.begin(),
                   std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  for (int lint = 0; lint < num_rows; ++lint) {
    std::wstringstream ss;
    ss << L"insert into \"tt 2\" values (" << m_small_int << "," << dec << "," << lint
       << "," << m_big_int << "," << m_real << "," << m_double << ")";
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }
}

void Table_tt2_with_quoted_identifier::load_data() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  // decimal is an std::array of unsigned char.  The strings is null terminated.
  std::wstring dec(decimal_.begin(),
                   std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  std::wstringstream ss;
  ss << L"insert into \"tt 2\" values (" << m_small_int << "," << dec << "," << m_int
     << "," << m_big_int << "," << m_real << "," << m_double << ")";

  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt2_with_quoted_identifier::zero_bind_data() {
  m_small_int = 0;
  m_int = 0;
  m_big_int = 0;
  m_real = 0;
  m_double = 0;
  min_decimal(decimal_);
}
bool Table_tt2_with_quoted_identifier::test_reference_values() {
  return test_max_values();
}

bool Table_tt2_with_quoted_identifier::test_max_values() {
  float float_err = (std::fabs(m_real - (std::numeric_limits<SQLREAL>::max)())) /
                    (std::numeric_limits<SQLREAL>::max)();
  constexpr float float_acceptable_err = 0.0002F;
  double double_err = (std::fabs(m_double - (std::numeric_limits<SQLDOUBLE>::max)())) /
                      (std::numeric_limits<SQLDOUBLE>::max)();
  constexpr double double_acceptable_err = 0.0002;
  std::string dec(decimal_.begin(),
                  std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  if (m_small_int == (std::numeric_limits<SQLSMALLINT>::max)() && dec == "999.9999" &&
      m_int == (std::numeric_limits<SQLINTEGER>::max)() &&
      m_big_int == (std::numeric_limits<SQLBIGINT>::max)() &&
      float_err <= float_acceptable_err && double_err <= double_acceptable_err) {
    return true;
  }
  std::cerr << "ERROR in cmp:"
            << "\n\t" << m_small_int << ":" << (std::numeric_limits<SQLSMALLINT>::max)()
            << "\n\t" << dec << ":999.99999"
            << "\n\t" << m_int << ":" << (std::numeric_limits<SQLINTEGER>::max)()
            << "\n\t" << m_big_int << ":" << (std::numeric_limits<SQLBIGINT>::max)()
            << "\n\t" << m_real << ":" << (std::numeric_limits<SQLREAL>::max)() << "\n\t"
            << m_double << ":" << (std::numeric_limits<SQLDOUBLE>::max)() << std::endl;

  return false;
}

void Table_tt2_with_quoted_identifier::max_bind_data() {
  // Note Windows may define a max macro. Extra () prevent macro expansion.
  m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  max_decimal(decimal_);
  m_int = (std::numeric_limits<SQLINTEGER>::max)();
  m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
  m_real = (std::numeric_limits<SQLREAL>::max)();
  m_double = (std::numeric_limits<SQLDOUBLE>::max)();
}

bool Table_tt2_with_quoted_identifier::test_min_values() {
  float float_err = (std::fabs(m_real - (std::numeric_limits<SQLREAL>::min)())) /
                    (std::numeric_limits<SQLREAL>::min)();
  constexpr float float_acceptable_err = 0.0002F;
  double double_err = (std::fabs(m_double - (std::numeric_limits<SQLDOUBLE>::min)())) /
                      (std::numeric_limits<SQLDOUBLE>::min)();
  constexpr double double_acceptable_err = 0.0002;

  std::string dec(decimal_.begin(),
                  std::find(std::begin(decimal_), std::end(decimal_), '\0'));
  if (m_small_int == ((std::numeric_limits<SQLSMALLINT>::min)() + 1) && dec == "0" &&
      m_int == ((std::numeric_limits<SQLINTEGER>::min)() + 1) &&
      m_big_int == ((std::numeric_limits<SQLBIGINT>::min)() + 1) &&
      float_err <= float_acceptable_err && double_err <= double_acceptable_err) {
    return true;
  }
  std::cerr << "ERROR in cmp:"
            << "\n\t" << m_small_int << ":" << (std::numeric_limits<SQLSMALLINT>::min)()
            << "\n\t" << dec << ":0"
            << "\n\t" << m_int << ":" << (std::numeric_limits<SQLINTEGER>::min)()
            << "\n\t" << m_big_int << ":" << (std::numeric_limits<SQLBIGINT>::min)()
            << "\n\t" << m_real << ":" << (std::numeric_limits<SQLREAL>::min)() << "\n\t"
            << m_double << ":" << (std::numeric_limits<SQLDOUBLE>::min)() << std::endl;

  return false;
}

void Table_tt2_with_quoted_identifier::min_bind_data() {
  // Note Windows may define a max macro. Extra () prevent macro expansion.
  m_small_int = (std::numeric_limits<SQLSMALLINT>::min)() + 1;
  min_decimal(decimal_);
  m_int = (std::numeric_limits<SQLINTEGER>::min)() + 1;
  m_big_int = (std::numeric_limits<SQLBIGINT>::min)() + 1;
  m_real = (std::numeric_limits<SQLREAL>::min)();
  m_real = boost::math::float_next(m_real);
  m_double = (std::numeric_limits<SQLDOUBLE>::min)();
  m_double = boost::math::float_next(m_double);
}

void Table_tt2_with_quoted_identifier::bind_param(Local_Handle& hstmt,
                                                  Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;
  RETCODE rc = SQLBindParameter(hstmt,
                                i++,
                                p_type,
                                SQL_C_SSHORT,
                                SQL_SMALLINT,
                                0,
                                0,
                                &m_small_int,
                                sizeof(SQLSMALLINT),
                                0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_CHAR, SQL_DOUBLE, 0, 0, &decimal_, 11, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_SLONG, SQL_INTEGER, 0, 0, &m_int, sizeof(SQLINTEGER), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_SBIGINT,
                        SQL_BIGINT,
                        0,
                        0,
                        &m_big_int,
                        sizeof(SQLBIGINT),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_FLOAT, SQL_REAL, 0, 0, &m_real, sizeof(SQLREAL), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_DOUBLE,
                        SQL_DOUBLE,
                        0,
                        0,
                        &m_double,
                        sizeof(SQLDOUBLE),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt2_with_quoted_identifier::bind_col(Local_Handle& hstmt) {
  SQLSMALLINT i = 1;
  RETCODE rc = SQLBindCol(hstmt, i++, SQL_C_SSHORT, &m_small_int, sizeof(SQLSMALLINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_CHAR, &decimal_, 10, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_SLONG, &m_int, sizeof(SQLINTEGER), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_SBIGINT, &m_big_int, sizeof(SQLBIGINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_FLOAT, &m_real, sizeof(SQLREAL), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_DOUBLE, &m_double, sizeof(SQLDOUBLE), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

/***********************/

Table_tt4::Table_tt4(L_connection& conn)
    : Base_tble(std::string("tt4"))
    , dr_conn(conn)
    , m_point(50)
    , m_line(200)
    , m_polygon(200)
    , m_multi_polygon(200)
    , m_multi_point(200)
    , m_multi_linestring(350) {}

const std::wstring Table_tt4::insert_stm =
    L"insert into tt4 values ('POINT(0 0)', 'LINESTRING(0 1, 2 2)', "
    L"'POLYGON((0 0,4 0,4 "
    L"4,0 0))','MULTIPOLYGON(((0 0,4 0,4 4,0 4,0 0)))', "
    L"'MULTIPOINT (10 40,40 30,20 20,30 10)', "
    L"'MULTILINESTRING ((10 10,20 20,10 40),(40 40,30 30,40 20,30 10))')";

const std::wstring Table_tt4::param_insert_stm =
    L"insert into tt4 values (?, ?, ?, ?, ?, ?)";

const std::wstring Table_tt4::sql_select = L"select * from tt4";

void Table_tt4::create_table() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_statment = L"drop table if exists tt4";
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  // sql_statment = L"create table tt3 (tm TIMESTAMP(6))";
  sql_statment =
      L"create table tt4 (m_point POINT, m_linestring LINESTRING, "
      L"m_polygon POLYGON, "
      L"m_multi_polygon MULTIPOLYGON, "
      L"m_multi_point MULTIPOINT, "
      L"m_multi_linestring MULTILINESTRING)";

  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt4::load_data() { /* loads via col bind */
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  RETCODE rc =
      SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(Table_tt4::insert_stm.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt4::zero_bind_data() {}

SQLLEN
find_end_of_value(std::vector<wchar_t>& value, SQLLEN len) {
  SQLLEN end_fat = value.size() - len;
  std::vector<wchar_t>::reverse_iterator fg = std::find_if(
      value.rbegin() + end_fat, value.rend(), [](wchar_t& x) { return x != '\0'; });
  return value.size() - (fg - value.rbegin());
}

bool Table_tt4::test_reference_values() {
  bool rc = true;

  m_point_len = find_end_of_value(m_point, m_point_len);
  if (m_ref_point != std::wstring(&m_point[0], &m_point[m_point_len])) {
    rc = false;
    std::wcout << L"ref_point cf failed [" << m_point_len << L"]|"
               << std::wstring(&m_point[0], &m_point[m_point_len]) << L"|\n";
  }

  m_line_len = find_end_of_value(m_line, m_line_len);
  if (m_ref_line != std::wstring(&m_line[0], &m_line[m_line_len])) {
    rc = false;
    std::wcout << L"ref_point cf failed [" << m_line_len << L"]|"
               << std::wstring(&m_line[0], &m_line[m_line_len]) << L"|\n";
  }

  m_polygon_len = find_end_of_value(m_polygon, m_polygon_len);
  if (m_ref_polygon != std::wstring(&m_polygon[0], &m_polygon[m_polygon_len])) {
    rc = false;
    std::wcout << L"ref_point cf failed [" << m_polygon_len << L"]|"
               << std::wstring(&m_polygon[0], &m_polygon[m_polygon_len]) << L"|\n";
  }

  m_multi_polygon_len = find_end_of_value(m_multi_polygon, m_multi_polygon_len);
  if (m_ref_multi_polygon !=
      std::wstring(&m_multi_polygon[0], &m_multi_polygon[m_multi_polygon_len])) {
    rc = false;
    std::wcout << L"ref_multi_polygon cf failed [" << m_multi_polygon_len << L"]|"
               << std::wstring(&m_multi_polygon[0], &m_multi_polygon[m_multi_polygon_len])
               << L"|\n";
  }
  m_multi_point_len = find_end_of_value(m_multi_point, m_multi_point_len);
  if (m_ref_multi_point !=
      std::wstring(&m_multi_point[0], &m_multi_point[m_multi_point_len])) {
    rc = false;
    std::wcout << L"ref_multi_point cf failed [" << m_multi_point_len << L"]|"
               << std::wstring(&m_multi_point[0], &m_multi_point[m_multi_point_len])
               << L"|\n";
  }
  m_multi_linestring_len = find_end_of_value(m_multi_linestring, m_multi_linestring_len);
  if (m_ref_multi_linestring !=
      std::wstring(&m_multi_linestring[0], &m_multi_linestring[m_multi_linestring_len])) {
    rc = false;
    std::wcout << L"ref_multi_linestring cf failed [" << m_multi_linestring_len << L"]|"
               << std::wstring(&m_multi_linestring[0],
                               &m_multi_linestring[m_multi_point_len])
               << L"|\n";
  }
  return rc;
}

bool Table_tt4::test_max_values() {
  return false;
}

void Table_tt4::max_bind_data() {}

void Table_tt4::min_bind_data() {}

void Table_tt4::bind_param(Local_Handle& hstmt, Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;

  RETCODE rc = SQLBindParameter(hstmt,
                                i++,
                                p_type,
                                SQL_C_WCHAR,
                                SQL_WVARCHAR,
                                0,
                                0,
                                (SQLPOINTER)m_ref_point.data(),
                                m_ref_point.length(),
                                NULL);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_WCHAR,
                        SQL_WVARCHAR,
                        0,
                        0,
                        (SQLPOINTER)m_ref_line.data(),
                        m_ref_line.length(),
                        NULL);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_WCHAR,
                        SQL_WVARCHAR,
                        0,
                        0,
                        (SQLPOINTER)m_ref_polygon.data(),
                        m_ref_polygon.length(),
                        NULL);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_WCHAR,
                        SQL_WVARCHAR,
                        0,
                        0,
                        (SQLPOINTER)m_ref_multi_polygon.data(),
                        m_ref_multi_polygon.length(),
                        NULL);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_WCHAR,
                        SQL_WVARCHAR,
                        0,
                        0,
                        (SQLPOINTER)m_ref_multi_point.data(),
                        m_ref_multi_point.length(),
                        NULL);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_WCHAR,
                        SQL_WVARCHAR,
                        0,
                        0,
                        (SQLPOINTER)m_ref_multi_linestring.data(),
                        m_ref_multi_linestring.size(),
                        NULL);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_tt4::bind_col(Local_Handle& hstmt) {
  SQLSMALLINT i = 1;
  RETCODE rc =
      SQLBindCol(hstmt, i++, SQL_WCHAR, &m_point[0], m_point.size(), &m_point_len);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_WCHAR, &m_line[0], m_line.size(), &m_line_len);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_WCHAR, &m_polygon[0], m_polygon.size(), &m_polygon_len);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt,
                  i++,
                  SQL_WCHAR,
                  &m_multi_polygon[0],
                  m_multi_polygon.size(),
                  &m_multi_polygon_len);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(
      hstmt, i++, SQL_WCHAR, &m_multi_point[0], m_multi_point.size(), &m_multi_point_len);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt,
                  i++,
                  SQL_WCHAR,
                  &m_multi_linestring[0],
                  m_multi_linestring.size(),
                  &m_multi_linestring_len);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

// sqlprepare

/*used to load a table and do a SQLPrepare on a select to get meta data*/

const std::wstring Table_sqlprepare::sql_select_str = L"select * from sqlprepare_table";

const std::wstring Table_sqlprepare::create_table_str_def1 =
    L"create table sqlprepare_table (m_text16 TEXT encoding dict(16))";
const std::wstring Table_sqlprepare::create_table_str_def2 =
    L"create table sqlprepare_table (m_int INTEGER, m_text16 TEXT encoding "
    L"dict(16))";
const std::wstring Table_sqlprepare::create_table_str_def3 =
    L"create table sqlprepare_table (m_text16 TEXT encoding dict(16), m_int "
    L"INTEGER)";
const std::wstring Table_sqlprepare::drop_table_str =
    L"drop table if exists sqlprepare_table";
Table_sqlprepare::Table_sqlprepare(L_connection& conn)
    : Base_tble(std::string("sqlprepare_table")), dr_conn(conn) {}
void Table_sqlprepare::create_table() {
  create_table(1);
}
void Table_sqlprepare::create_table(
    unsigned int index) {  // index defaults to 1 in header
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  RETCODE rc = SQLExecDirect(
      hstmt, const_cast<SQLWCHAR*>(Table_sqlprepare::drop_table_str.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  switch (index) {
    case 1: {
      rc = SQLExecDirect(
          hstmt,
          const_cast<SQLWCHAR*>(Table_sqlprepare::create_table_str_def1.c_str()),
          SQL_NTS);
      break;
    }
    case 2: {
      rc = SQLExecDirect(
          hstmt,
          const_cast<SQLWCHAR*>(Table_sqlprepare::create_table_str_def2.c_str()),
          SQL_NTS);
      break;
    }
    case 3: {
      rc = SQLExecDirect(
          hstmt,
          const_cast<SQLWCHAR*>(Table_sqlprepare::create_table_str_def3.c_str()),
          SQL_NTS);
      break;
    }
    default:
      throw std::runtime_error("invalid index supplied");
  }
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

bool Table_sqlprepare::test_reference_values() {
  throw std::runtime_error(
      "test_reference_values with param not implement in this class");
}

bool Table_sqlprepare::test_reference_values(
    unsigned int index,
    const std::vector<std::wstring>& values) const {
  switch (index) {
    case 1: {
      bool xxx = (values.size() == 1 && values[0].compare(L"VARCHAR"));
      return xxx;
    }
    case 2: {
      return (values.size() == 2 && values[0].compare(L"VARCHAR") &&
              values[1].compare(L"INTEGER"));
    }
    case 3: {
      return (values.size() == 2 && values[0].compare(L"INTEGER") &&
              values[1].compare(L"VARCHAR"));
    }
    default:
      throw std::range_error("invalid index supplied");
  }
  return false;
}

Table_types::Table_types(L_connection& conn)
    : Base_tble(std::string("table_types")), dr_conn(conn) {}

const std::wstring Table_types::param_insert_stm =
    L"insert into table_types(p_bigint, p_ubigint, p_date, p_timestamp3, p_timestamp9, "
    L"p_time, "
    L"p_decimal, p_string, m_smallint, m_int, m_real, m_double) values (?, ?, ?, ?, ?, ?,"
    L"?, ?, ?, ?, ?, ?)";

const std::wstring Table_types::sql_select = L"select * from table_types";

void Table_types::create_table() {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());

  std::wstring sql_statment = L"drop table if exists table_types";
  RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  sql_statment =
      L"create table table_types (p_bigint BIGINT, p_ubigint BIGINT, p_date DATE, "
      L"p_timestamp3 TIMESTAMP(3), p_timestamp9 TIMESTAMP(9), p_time TIME, p_decimal "
      L"DECIMAL(4,2), p_string TEXT, "
      L"m_smallint SMALLINT, m_int INTEGER, m_real REAL, m_double DOUBLE)";

  rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(sql_statment.c_str()), SQL_NTS);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_types::load_data() {
  load_data(1);
}

bool Table_types::test_reference_values() {
  std::array<char, 11> reference_value;
  reference_value.fill('X');
  if (quote_set_) {
    reference_value[5] = '\'';
  }
  reference_value[10] = '\0';
  bool rc = true;
  if (integer_ != ref_integer_ || text_encoding_none_ != reference_value) {
    std::cerr << "Error in int or string compare"
              << "\n\t" << integer_ << ":" << ref_integer_ << "\n\t"
              << std::string(text_encoding_none_.begin(), text_encoding_none_.end() - 1)
              << ":" << std::string(reference_value.begin(), reference_value.end() - 1)
              << std::endl;
    rc = false;
  }

  if (date_.day != ref_date_.day || date_.month != ref_date_.month ||
      date_.year != ref_date_.year) {
    std::cerr << L"Error in date compar\n"
              << "\n\t" << date_.day << ":" << ref_date_.day << "\n\t" << date_.month
              << ":" << ref_date_.month << "\n\t" << date_.year << ":" << ref_date_.year
              << std::endl;
    rc = false;
  }
  return rc;
}

void Table_types::zero_bind_data() {
  bigint_signed_ = 0;
  bigint_unsigned_ = 0;
  date_ = {1400, 1, 1};
  timestamp3_ = {1400, 1, 1, 0, 00, 00, 0};
  timestamp9_ = {1400, 1, 1, 0, 00, 00, 0};
  time_ = {0, 0, 0};
  decimal_ = {'0', '0', '0', '0', '0'};
  text_encoding_none_.fill(' ');
  smallint_ = 0;
  integer_ = 0;
  real_ = 0;
  double_ = 0;
}

void Table_types::max_bind_data() {
  text_encoding_none_.fill('X');
  size_t x1 = text_encoding_none_.size();
  text_encoding_none_[x1 - 1] = '\0';
  integer_ = ref_integer_;
}
void Table_types::add_quote_to_text() {
  text_encoding_none_[5] = '\'';
  quote_set_ = true;
}
void Table_types::min_bind_data() {}

void Table_types::bind_param(Local_Handle& hstmt, Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;

  RETCODE rc = SQLBindParameter(hstmt,
                                i++,
                                p_type,
                                SQL_C_SBIGINT,
                                SQL_BIGINT,
                                0,
                                0,
                                &bigint_signed_,
                                sizeof(SQLBIGINT),
                                0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_UBIGINT,
                        SQL_BIGINT,
                        0,
                        0,
                        &bigint_unsigned_,
                        sizeof(SQLBIGINT),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_DATE,
                        SQL_TYPE_DATE,
                        9,
                        0,
                        &date_,
                        sizeof(date_),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  SQLSMALLINT precis = 3;
  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        23,
                        precis,
                        &timestamp3_,
                        sizeof(timestamp3_),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  precis = 9;
  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        23,
                        precis,
                        &timestamp9_,
                        sizeof(timestamp9_),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIME,
                        SQL_TYPE_TIME,
                        9,
                        0,
                        &time_,
                        sizeof(time_),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc =
      SQLBindParameter(hstmt, i++, p_type, SQL_C_CHAR, SQL_DOUBLE, 0, 0, &decimal_, 6, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_CHAR,
                        SQL_VARCHAR,
                        0,
                        0,
                        &text_encoding_none_[0],
                        text_encoding_none_.size(),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_SSHORT,
                        SQL_SMALLINT,
                        0,
                        0,
                        &smallint_,
                        sizeof(SQLSMALLINT),
                        0);

  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_LONG, SQL_INTEGER, 0, 0, &integer_, sizeof(integer_), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_FLOAT, SQL_REAL, 0, 0, &real_, sizeof(real_), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_DOUBLE, SQL_DOUBLE, 0, 0, &double_, sizeof(double_), 0);

  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_types::bind_param_array(Local_Handle& hstmt, Param_type param_type) {
  SQLSMALLINT p_type = std::underlying_type<Param_type>::type(param_type);
  SQLSMALLINT i = 1;

  RETCODE rc =
      SQLSetStmtAttr(hstmt, SQL_ATTR_PARAM_BIND_TYPE, SQL_PARAM_BIND_BY_COLUMN, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  SQLULEN array_size = block_label.size();

  rc = SQLSetStmtAttr(hstmt, SQL_ATTR_PARAMSET_SIZE, (SQLPOINTER)array_size, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_SBIGINT,
                        SQL_BIGINT,
                        0,
                        0,
                        &block_bigint_signed_,
                        sizeof(SQLBIGINT),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_UBIGINT,
                        SQL_BIGINT,
                        0,
                        0,
                        &block_bigint_unsigned_[0],
                        sizeof(SQLBIGINT),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_DATE,
                        SQL_TYPE_DATE,
                        9,
                        0,
                        &block_date_,
                        sizeof(block_date_[0]),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  SQLSMALLINT precis = 3;
  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        23,
                        precis,
                        &block_timestamp3_,
                        sizeof(block_timestamp3_[0]),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  precis = 9;
  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIMESTAMP,
                        SQL_TYPE_TIMESTAMP,
                        23,
                        precis,
                        &block_timestamp9_,
                        sizeof(block_timestamp9_[0]),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_TYPE_TIME,
                        SQL_TYPE_TIME,
                        9,
                        0,
                        &block_time_,
                        sizeof(block_time_[0]),
                        nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(
      hstmt, i++, p_type, SQL_C_CHAR, SQL_DOUBLE, 0, 0, &block_decimal_[0], 6, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_CHAR,
                        SQL_VARCHAR,
                        0,
                        0,
                        &block_label[0],
                        block_label[0].size(),
                        &return_label_indicators[0]);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_SSHORT,
                        SQL_SMALLINT,
                        0,
                        0,
                        &block_smallint_[0],
                        sizeof(SQLSMALLINT),
                        0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_LONG,
                        SQL_INTEGER,
                        0,
                        0,
                        &block_int_[0],
                        sizeof(integer_),
                        &return_int_indicators[0]);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_FLOAT,
                        SQL_REAL,
                        0,
                        0,
                        &block_real_[0],
                        sizeof(real_),
                        &return_int_indicators[0]);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindParameter(hstmt,
                        i++,
                        p_type,
                        SQL_C_DOUBLE,
                        SQL_DOUBLE,
                        0,
                        0,
                        &block_double_[0],
                        sizeof(double_),
                        &return_int_indicators[0]);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_types::bind_col(Local_Handle& hstmt) {
  SQLSMALLINT i = 1;
  RETCODE rc =
      SQLBindCol(hstmt, i++, SQL_C_SBIGINT, &bigint_signed_, sizeof(SQLBIGINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_UBIGINT, &bigint_unsigned_, sizeof(SQLBIGINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_DATE, &date_, sizeof(date_), nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(
      hstmt, i++, SQL_C_TYPE_TIMESTAMP, &timestamp3_, sizeof(timestamp3_), nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_TYPE_TIME, &time_, sizeof(time_), nullptr);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_CHAR, &decimal_, 10, 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(
      hstmt, i++, SQL_C_CHAR, &text_encoding_none_[0], text_encoding_none_.size(), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_SSHORT, &smallint_, sizeof(SQLSMALLINT), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_LONG, &integer_, sizeof(int), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_FLOAT, &real_, sizeof(SQLREAL), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);

  rc = SQLBindCol(hstmt, i++, SQL_C_DOUBLE, &double_, sizeof(SQLDOUBLE), 0);
  TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
}

void Table_types::load_data(int num_rows) {
  Local_Handle hstmt(SQL_HANDLE_STMT);
  hstmt.allocate(dr_conn.get_connection());
  std::wstring dec(&decimal_[0], &decimal_[5]);
  for (int lint = 0; lint < num_rows; ++lint) {
    std::wstringstream ss;
    ss << L"insert into table_types values (" << std::to_wstring(bigint_signed_) << L","
       << std::to_wstring(bigint_unsigned_) << L",'" << temporal_converter(date_)
       << L"','" << temporal_converter(timestamp3_) << L"','"
       << temporal_converter(timestamp9_) << L"','" << temporal_converter(time_) << L"','"
       << dec << L"','"
       << std::wstring(text_encoding_none_.begin(), text_encoding_none_.end() - 1)
       << L"'," << smallint_ << L"," << integer_ << L"," << real_ << L"," << double_
       << L")";
    RETCODE rc = SQLExecDirect(hstmt, const_cast<SQLWCHAR*>(ss.str().c_str()), SQL_NTS);
    TEST_AND_THROW(rc, hstmt, SQL_SUCCESS, SQL_SUCCESS_WITH_INFO);
  }
}
bool Table_types::test_max_values() {
  return true;
}
