#pragma once

#if _WIN32
#include <Windows.h>
#endif
#include <sqlext.h>
#include <sqltypes.h>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "sql.h"

SQLINTEGER sql_tm_2_c_tm(const SQL_TIMESTAMP_STRUCT& s_tm, struct tm& structtm);

std::string get_sql_details(void* hdle, SQLSMALLINT htype);

std::wstring construct_gmt_tm_str_w(const SQL_TIMESTAMP_STRUCT& s_tm,
                                    unsigned int precision);
class Local_Handle;

std::string test_and_throw(std::string file_name,
                           unsigned int line_no,
                           Local_Handle& hndle,
                           RETCODE rc,
                           RETCODE ref_rc1,
                           RETCODE ref_rc2);
std::string get_sql_details(Local_Handle& hdle);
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
class Local_Handle {
 public:
  Local_Handle(SQLSMALLINT ref) : m_ref(ref), m_handle(nullptr) {}

  void allocate(void* p_handle) {
    TEST_AND_THROW(SQLAllocHandle(m_ref, p_handle, &m_handle),
                   *this,
                   SQL_SUCCESS,
                   SQL_SUCCESS_WITH_INFO);
  }

  operator void*() { return m_handle; }
  SQLSMALLINT get_ref() { return m_ref; }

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
  SQLSMALLINT m_ref;
  void* m_handle;
};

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
