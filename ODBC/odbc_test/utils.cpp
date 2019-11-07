#include "pch.h"

#include <array>
#include <mutex>
#include "utils.h"

std::once_flag flag;

SQLINTEGER
sql_tm_2_c_tm(const SQL_TIMESTAMP_STRUCT& s_tm, struct tm& structtm) {
#if WIN32
#define putenv _putenv
#endif
  std::call_once(flag, []() {
    const std::string tz{"TZ=UTC"};
    putenv(const_cast<char*>(tz.c_str()));
  });

  structtm.tm_year = s_tm.year - 1900;
  structtm.tm_mon = s_tm.month - 1;
  structtm.tm_mday = s_tm.day;
  structtm.tm_hour = s_tm.hour;
  structtm.tm_min = s_tm.minute;
  structtm.tm_sec = s_tm.second;

  mktime(&structtm);

  return s_tm.fraction;
}

std::wstring construct_gmt_tm_str_w(const SQL_TIMESTAMP_STRUCT& s_tm,
                                    unsigned int precision) {
  struct tm c_time_struct;

  // block of chars to hold the times string
  std::vector<char> tm_string(100);

  // returns the number of nano seconds
  double nano_sec = sql_tm_2_c_tm(s_tm, c_time_struct);

  size_t stamp_len = 0;
  if (precision == 0) {
    stamp_len =
        strftime(&tm_string[0], tm_string.size(), "%Y-%m-%d %H:%M:%S", &c_time_struct);
  } else {
    // convert to a fraction of seconds => 1000ns = 0.0000001s
    nano_sec /= pow(10, 9);

    // want to add the number of nano seconds to the end of the date time string
    // convert to a stream to allow control of precision and then append to the
    // date time format string removing the leading 0 and decimal point at the same time
    std::stringstream float_stream;
    float_stream << std::fixed << std::setprecision(precision) << nano_sec;
    std::string format_str =
        "%Y-%m-%d %H:%M:%S." + float_stream.str().substr(2, format_str.size() - 2);

    stamp_len =
        strftime(&tm_string[0], tm_string.size(), format_str.c_str(), &c_time_struct);
  }
  return std::wstring(tm_string.begin(), tm_string.begin() + stamp_len);
}

/**
 * Simple wrapper function to test and throw when an invalid return code is detected
 */
std::string test_and_throw(std::string file_name,
                           unsigned int line_no,
                           Local_Handle& hndle,
                           RETCODE rc,
                           RETCODE ref_rc1,
                           RETCODE ref_rc2) {
  if (rc == ref_rc1 || rc == ref_rc2) {
    if (rc == SQL_SUCCESS_WITH_INFO) {
      return get_sql_details(hndle);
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

  err_msg << get_sql_details(hndle);
  std::runtime_error ex(err_msg.str());
  std::cout << err_msg.str() << std::endl;
  throw(ex);
}

std::string get_sql_details(void* hdle, SQLSMALLINT htype) {
  std::array<SQLWCHAR, SQL_SQLSTATE_SIZE + 1> sqlstate;
  std::array<SQLWCHAR, SQL_MAX_MESSAGE_LENGTH + 1> buffer;
  std::stringstream msg;
  SQLSMALLINT i = 1;
  SQLSMALLINT length;
  SQLINTEGER sqlcode;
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
    msg << "SQLSTATE[" << state << "].Native Error Code[" << sqlcode
        << "]. Details:" << details;
    i++;
  }
  return msg.str();
}

std::string get_sql_details(Local_Handle& hdle) {
  return get_sql_details(hdle, hdle.get_ref());
}
