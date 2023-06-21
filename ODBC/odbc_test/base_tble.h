#pragma once

#include <array>
#include "utils.h"

enum class Param_type : SQLSMALLINT {
  input = SQL_PARAM_INPUT,
  output = SQL_PARAM_OUTPUT,
  input_output = SQL_PARAM_INPUT_OUTPUT
};

// Utility class to initalise and bind
// the variables for table.
// Used in several tests
class Base_tble {
 public:
  virtual void create_table() = 0;
  virtual void load_data() = 0;
  virtual bool test_max_values() = 0;
  virtual bool test_reference_values() = 0;
  virtual void zero_bind_data() = 0;
  virtual void max_bind_data() = 0;
  virtual void min_bind_data() = 0;
  virtual void bind_param(Local_Handle& hstmt, Param_type param_type) = 0;
  virtual void bind_col(Local_Handle& hstmt) = 0;
  virtual ~Base_tble() = 0;
  virtual std::string tablename() { return m_tablename; }

 protected:
  explicit Base_tble(std::string tbname) : m_tablename(tbname) {}

 private:
  std::string m_tablename;
};

class Table_tt1 : public Base_tble {
 public:
  static const std::wstring param_insert_stm;  // L"insert into tt1 values (?)"
  static const std::wstring sql_select;        // L"select * from tt1"

  explicit Table_tt1(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void load_data();
  void load_data(int num_rows);
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);
  void add_special_char_to_text();

 private:
  L_connection& dr_conn;
  const std::string m_label = "Peter";
  std::array<char, 1024> m_output_buffer;
  int m_int = (std::numeric_limits<SQLINTEGER>::max)();
};

class Table_types : public Base_tble {
 public:
  static const std::wstring param_insert_stm;
  static const std::wstring sql_select;

  explicit Table_types(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void load_data();
  void load_data(int num_rows);
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);
  void add_quote_to_text();
  void bind_param_array(Local_Handle& hstmt, Param_type param_type);

  const SQL_TIMESTAMP_STRUCT ref_timestamp9_ = {1957, 10, 18, 13, 01, 01, 1};
  const SQL_TIMESTAMP_STRUCT ref_timestamp3_ = {1999, 12, 31, 23, 59, 59, 1000000};

 private:
  bool quote_set_ = false;  // indicates a quote set in text data.
  L_connection& dr_conn;

  static constexpr int block_size_ = 3;
  // BIGINT
  const SQLBIGINT ref_bigint_signed_ = -10;
  SQLBIGINT bigint_signed_ = ref_bigint_signed_;
  std::array<SQLBIGINT, block_size_> block_bigint_signed_ = {
      {ref_bigint_signed_, ref_bigint_signed_, ref_bigint_signed_}};
  const SQLUBIGINT ref_bigint_unsigned_ = 10;
  SQLUBIGINT bigint_unsigned_ = ref_bigint_unsigned_;
  std::array<SQLUBIGINT, block_size_> block_bigint_unsigned_ = {
      {ref_bigint_unsigned_, ref_bigint_unsigned_, ref_bigint_unsigned_}};

  // boolean
  // const bool ref_boolean_ = true;
  // const bool boolean_ = ref_boolean_;
  // std::array<bool, block_size_> block_boolean_ = {{ref_boolean_, ref_boolean_,
  // ref_boolean_}};

  // date
  const SQL_DATE_STRUCT ref_date_ = {1400, 1, 1};
  SQL_DATE_STRUCT date_ = ref_date_;
  std::array<SQL_DATE_STRUCT, block_size_> block_date_ = {
      {ref_date_, ref_date_, ref_date_}};
  // timestamp

  SQL_TIMESTAMP_STRUCT timestamp3_ = ref_timestamp3_;
  std::array<SQL_TIMESTAMP_STRUCT, block_size_> block_timestamp3_ = {
      {ref_timestamp3_, ref_timestamp3_, ref_timestamp3_}};

  SQL_TIMESTAMP_STRUCT timestamp9_ = ref_timestamp9_;
  std::array<SQL_TIMESTAMP_STRUCT, block_size_> block_timestamp9_ = {
      {ref_timestamp9_, ref_timestamp9_, ref_timestamp9_}};

  // time
  const SQL_TIME_STRUCT ref_time_ = {12, 30, 41};
  SQL_TIME_STRUCT time_ = ref_time_;
  std::array<SQL_TIME_STRUCT, block_size_> block_time_ = {
      {ref_time_, ref_time_, ref_time_}};

  // decimal
  const std::array<SQLDECIMAL, 6> ref_decimal_{{'9', '9', '.', '0', '1', '\0'}};
  std::array<SQLDECIMAL, 6> decimal_ = ref_decimal_;
  std::array<std::array<SQLDECIMAL, 6>, 3> block_decimal_{
      {ref_decimal_, ref_decimal_, ref_decimal_}};

  // TEXT Encoding None
  std::array<char, 11> text_encoding_none_{"XXXXXXXXXX"};
  std::array<std::array<char, 11>, 3> block_label = {
      {text_encoding_none_, text_encoding_none_, text_encoding_none_}};

  // smallint
  const SQLSMALLINT ref_smallint_ = 10;
  SQLSMALLINT smallint_ = ref_smallint_;
  std::array<SQLSMALLINT, 3> block_smallint_ = {
      {ref_smallint_, ref_smallint_, ref_smallint_}};

  // integer
  const SQLINTEGER ref_integer_ = (std::numeric_limits<SQLINTEGER>::max)();
  SQLINTEGER integer_ = ref_integer_;
  std::array<int, 3> block_int_ = {{(std::numeric_limits<SQLINTEGER>::max)(),
                                    0,
                                    (std::numeric_limits<SQLINTEGER>::min)() + 1}};

  // float
  const SQLREAL ref_real_ = (std::numeric_limits<SQLREAL>::max)();
  SQLREAL real_ = ref_real_;
  std::array<SQLREAL, 3> block_real_ = {
      {(std::numeric_limits<SQLREAL>::max)(), 0, (std::numeric_limits<SQLREAL>::max)()}};

  // double
  const SQLDOUBLE ref_double_ = (std::numeric_limits<SQLDOUBLE>::max)();
  SQLDOUBLE double_ = ref_double_;

  std::array<double, 3> block_double_ = {{(std::numeric_limits<SQLDOUBLE>::max)(),
                                          0,
                                          (std::numeric_limits<SQLDOUBLE>::max)()}};

  std::array<SQLLEN, 3> return_int_indicators = {{0, 0, 0}};
  std::array<SQLLEN, 3> return_label_indicators = {{SQL_NTS, SQL_NTS, SQL_NTS}};
};

class Table_tt2 : public Base_tble {
 public:
  static const std::wstring
      param_insert_stm;  // L"insert into tt2 values (?, ?, ?, ?, ?, ? , ?)"
  static const std::wstring sql_select;  // L"select * from tt2"

  explicit Table_tt2(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void load_data();
  void load_data(int num_rows);
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  bool test_min_values();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);

 private:
  L_connection& dr_conn;

  // Note Windows may define a max macro. Extra () prevent macro expansion.
  SQLSMALLINT m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  SQLINTEGER m_int = (std::numeric_limits<SQLINTEGER>::max)();
  SQLBIGINT m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
  SQLREAL m_real = (std::numeric_limits<SQLREAL>::max)();
  SQLDOUBLE m_double = (std::numeric_limits<SQLDOUBLE>::max)();
  std::array<SQLDECIMAL, 11> decimal_;  //= "999.999999"
};

class Table_tt2_with_quoted_identifier : public Base_tble {
 public:
  static const std::wstring param_insert_stm;
  static const std::wstring sql_select;

  explicit Table_tt2_with_quoted_identifier(L_connection& conn);
  void create_table();
  void load_data();
  void load_data(int num_rows);
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  bool test_min_values();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);

 private:
  L_connection& dr_conn;

  // Note Windows may define a max macro. Extra () prevent macro expansion.
  SQLSMALLINT m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  SQLINTEGER m_int = (std::numeric_limits<SQLINTEGER>::max)();
  SQLBIGINT m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
  SQLREAL m_real = (std::numeric_limits<SQLREAL>::max)();
  SQLDOUBLE m_double = (std::numeric_limits<SQLDOUBLE>::max)();
  std::array<SQLDECIMAL, 11> decimal_;  //= "999.999999"
};

class Table_tt3 : public Base_tble {
 public:
  static const std::wstring param_insert_stm;  // = L"insert into tt3 values (?, ?, ?)";
  static const std::wstring sql_select;        // select * from tt3
  static const std::wstring sql_select_year_fn;

  explicit Table_tt3(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void load_data();
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);

 private:
  L_connection& dr_conn;
  SQLLEN m_x = 0;
  // Note Windows may define a max macro. Extra () prevent macro expansion.
  // SQLSMALLINT m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  const SQL_TIMESTAMP_STRUCT ref_tm3 = {1969, 12, 31, 23, 59, 59, 1000000};
  const SQL_TIMESTAMP_STRUCT ref_tm6 = {1970, 12, 31, 23, 59, 59, 1000};
  const SQL_TIMESTAMP_STRUCT ref_tm9 = {1970, 12, 31, 23, 59, 59, 1};

  SQL_TIMESTAMP_STRUCT m_tm3 = ref_tm3;
  SQL_TIMESTAMP_STRUCT m_tm6 = ref_tm6;
  SQL_TIMESTAMP_STRUCT m_tm9 = ref_tm9;
};

class Table_tt4 : public Base_tble {
 public:
  static const std::wstring param_insert_stm;  // = L"insert into tt4 values (?, ?)";
  static const std::wstring sql_select;        // select * from tt4
  static const std::wstring
      insert_stm;  // = L"insert into tt4 values ('point(0 0)', 'point(1 1)')";

  explicit Table_tt4(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void load_data();
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);

 private:
  L_connection& dr_conn;
  SQLLEN m_x = 0;
  // Note Windows may define a max macro. Extra () prevent macro expansion.
  // SQLSMALLINT m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  std::vector<wchar_t> m_point;
  SQLLEN m_point_len = 0;
  std::vector<wchar_t> m_line;
  SQLLEN m_line_len = 0;
  std::vector<wchar_t> m_polygon;
  SQLLEN m_polygon_len = 0;
  std::vector<wchar_t> m_multi_polygon;
  SQLLEN m_multi_polygon_len = 0;
  std::vector<wchar_t> m_multi_point;
  SQLLEN m_multi_point_len = 0;
  std::vector<wchar_t> m_multi_linestring;
  SQLLEN m_multi_linestring_len = 0;

  std::wstring m_ref_point = L"POINT (0 0)";
  std::wstring m_ref_line = L"LINESTRING (0 1,2 2)";
  std::wstring m_ref_polygon = L"POLYGON ((0 0,4 0,4 4,0 0))";
  std::wstring m_ref_multi_polygon = L"MULTIPOLYGON (((0 0,4 0,4 4,0 4,0 0)))";
  std::wstring m_ref_multi_point = L"MULTIPOINT (10 40,40 30,20 20,30 10)";
  std::wstring m_ref_multi_linestring =
      L"MULTILINESTRING ((10 10,20 20,10 40),(40 40,30 30,40 20,30 10))";
};

class Table_sqlprepare : public Base_tble {
  /*used to load a table and do a SQLPrepare on a select to get meta data*/
 public:
  static const std::wstring create_table_str_def1;
  static const std::wstring create_table_str_def2;
  static const std::wstring create_table_str_def3;
  static const std::wstring drop_table_str;
  static const std::wstring sql_select_str;  // L"select * from sqlprepare_table"

  explicit Table_sqlprepare(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void create_table(unsigned int index);
  void load_data() {}
  [[maybe_unused]] void load_data([[maybe_unused]] int num_rows = 0) {
    throw std::runtime_error("load_data not implement for this class ");
  }
  bool test_max_values() { return false; }
  bool test_reference_values();
  bool test_reference_values(unsigned int index,
                             const std::vector<std::wstring>& values) const;
  void zero_bind_data() {}
  void max_bind_data() {}
  void min_bind_data() {}
  [[maybe_unused]] void bind_param([[maybe_unused]] Local_Handle& hstmt,
                                   [[maybe_unused]] Param_type param_type) {
    throw std::runtime_error("bind_param not implement for this class ");
  }
  [[maybe_unused]] void bind_col([[maybe_unused]] Local_Handle& hstmt) {
    throw std::runtime_error("bind_col not implement for this class ");
  }

  // private:
  L_connection& dr_conn;
  const std::string m_label = "sqlprepare_table";
};

class Table_numeric : public Base_tble {
 public:
  static const std::wstring param_insert_stm;
  static const std::wstring sql_select;

  explicit Table_numeric(L_connection& conn);  // : dr_conn(conn) {}
  void create_table();
  void load_data();
  void load_data(int num_rows);
  bool test_max_values();
  bool test_reference_values();
  void zero_bind_data();
  void max_bind_data();
  void min_bind_data();
  bool test_min_values();
  void bind_param(Local_Handle& hstmt, Param_type param_type);
  void bind_col(Local_Handle& hstmt);

 private:
  L_connection& dr_conn;

  // Note Windows may define a max macro. Extra () prevent macro expansion.
  SQLSMALLINT m_small_int = (std::numeric_limits<SQLSMALLINT>::max)();
  SQLINTEGER m_int = (std::numeric_limits<SQLINTEGER>::max)();
  SQLBIGINT m_big_int = (std::numeric_limits<SQLBIGINT>::max)();
  SQLREAL m_real = (std::numeric_limits<SQLREAL>::max)();
  SQLDOUBLE m_double = (std::numeric_limits<SQLDOUBLE>::max)();
  std::array<SQLDECIMAL, 11> decimal_;
  SQLSCHAR tiny_ = 127;
};
