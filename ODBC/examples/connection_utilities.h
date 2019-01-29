/*
 * Copyright 2018 OmniSci, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef CONNECTION_UTILITIES_H
#define CONNECTION_UTILITIES_H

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

class Local_Handle;

std::string test_and_throw(std::string file_name,
                           unsigned int line_no,
                           Local_Handle& hndle,
                           RETCODE rc,
                           RETCODE ref_rc1,
                           RETCODE ref_rc2) throw(std::runtime_error);
std::string get_sql_details(Local_Handle& hdle, SQLRETURN rc);
#define TEST_AND_THROW(rc, hndle, ref_rc1, ref_rc2) \
  test_and_throw(__FILE__, __LINE__, hndle, rc, ref_rc1, ref_rc2)

/**
 * Simple class to manage different ODBC handles and ensure
 * SQLFreeHandle is called with the correct params.
 *
 * Note: the class can not be copied or assigned
 *
 */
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

/*
 * Class to manage odbc connections as RAII
 *
 * The class has a virtual destructor and a
 * protected constructor.  It should only be
 * used as a super class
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
    RETCODE rc = SQLDisconnect(m_hdbc);
    if (rc != SQLDisconnect(m_hdbc))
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
#endif  // PROJECT_CONNECTION_UTILITIES_H
