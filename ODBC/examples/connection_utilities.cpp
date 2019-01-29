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

#include "connection_utilities.h"
#include <array>

/**
 * Simple wrapper function to call for more information when appropriate or to
 * throw
 * when an invalid return code is detected
 */
std::string test_and_throw(std::string file_name,
                           unsigned int line_no,
                           Local_Handle& hndle,
                           RETCODE rc,
                           RETCODE ref_rc1,
                           RETCODE ref_rc2) throw(std::runtime_error) {
  if (rc == ref_rc1 || rc == ref_rc2) {
    if (rc == SQL_SUCCESS_WITH_INFO) {
      return get_sql_details(hndle, rc);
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

  err_msg << get_sql_details(hndle, rc);
  std::runtime_error ex(err_msg.str());
  std::cout << err_msg.str() << std::endl;
  throw(ex);
}

std::string get_sql_details(Local_Handle& hdle, SQLRETURN rc) {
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
    std::string state(&sqlstate[0], &sqlstate[SQL_SQLSTATE_SIZE]);
    std::string details(&buffer[0], &buffer[length]);
    msg << "SQLSTATE: " << state << "\nNative Error Code:" << sqlcode
        << "\ndetails:" << details << "\n";
    i++;
  }
  std::cout << msg.str() << std::endl;
  return msg.str();
}
