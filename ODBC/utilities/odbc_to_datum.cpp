#define WIN32_LEAN_AND_MEAN
#include "odbc_to_datum.h"
#include <boost/core/ignore_unused.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/numeric/conversion/cast.hpp>

#include <map>
#include "BadDefaultParamException.h"
#include "gen-cpp/OmniSci.h"
/*
 * enum to generate unique type identifies for conversions of data to
 * send to the backend.  Note while integral data in the backend
 * is currently signed, the data types passed down from the ODBC/Simba
 * layer may be unsigned and need to be interpreted as such when being
 * inserted into the thrift transport fields.  Hence the SIGNED_OFFSET
 * calculations.
 */
constexpr unsigned int SIGNED_SHIFT = 8;
constexpr int SIGNED_OFFSET = true << SIGNED_SHIFT;
enum class ODBC_SQL_TYPES : int {
  ODBC_SQL_LONGVARCHAR = SQL_LONGVARCHAR,
  ODBC_SQL_BINARY = SQL_BINARY,
  ODBC_SQL_VARBINARY = SQL_VARBINARY,
  ODBC_LONVARBINARY = SQL_LONGVARBINARY,

  ODBC_SQL_BIGINT = SQL_BIGINT,
  ODBC_SQL_UBIGINT = SQL_BIGINT + SIGNED_OFFSET,

  ODBC_SQL_TINYINT = SQL_TINYINT,
  ODBC_SQL_UTINYINT = SQL_TINYINT + SIGNED_OFFSET,

  ODBC_SQL_BIT = SQL_BIT,

  ODBC_SQL_UNKNOWN = SQL_UNKNOWN_TYPE,
  ODBC_SQL_CHAR = SQL_CHAR,
  ODBC_SQL_NUMERIC = SQL_NUMERIC,
  ODBC_SQL_DECIMAL = SQL_DECIMAL,
  ODBC_SQL_INTEGER = SQL_INTEGER,
  ODBC_SQL_UINTEGER = SQL_INTEGER + SIGNED_OFFSET,

  ODBC_SQL_SMALLINT = SQL_SMALLINT,
  ODBC_SQL_USMALLINT = SQL_SMALLINT + SIGNED_OFFSET,

  ODBC_SQL_FLOAT = SQL_FLOAT,

  ODBC_SQL_REAL = SQL_REAL,
  ODBC_SQL_DOUBLE = SQL_DOUBLE,
  ODBC_SQL_VARCHAR = SQL_VARCHAR,
  ODBC_SQL_DATETIME = SQL_DATETIME,
  ODBC_SQL_TYPE_DATE = SQL_TYPE_DATE,
  ODBC_SQL_DATE = ODBC_SQL_TYPE_DATE,
  ODBC_SQL_TYPE_TIME = SQL_TYPE_TIME,
  ODBC_SQL_TIME = ODBC_SQL_TYPE_TIME,

  ODBC_SQL_TYPE_TIMESTAMP = SQL_TYPE_TIMESTAMP,
  ODBC_SQL_TIMESTAMP = ODBC_SQL_TYPE_TIMESTAMP
};

template <class DATUM_TYPE, class ODBC_TYPE>
void odbc_to_datum(std::vector<DATUM_TYPE>& column,
                   const void* source,
                   unsigned int source_len) {
  boost::ignore_unused(source_len);
  const DATUM_TYPE* datum = reinterpret_cast<const DATUM_TYPE*>(source);
  column.push_back(static_cast<DATUM_TYPE>(*datum));
}

template <>
void odbc_to_datum<std::string, const simba_char*>(std::vector<std::string>& column,
                                                   const void* source,
                                                   unsigned int source_len) {
  const simba_char* cStr = reinterpret_cast<const simba_char*>(source);
  std::string xxx(cStr, cStr + source_len);
  column.push_back(std::string(cStr, cStr + source_len));
}

using DATUM_String_conversion_fn = void (*)(std::vector<std::string>&,
                                            const void*,
                                            unsigned int);
using DATUM_Numeric_conversion_fn = void (*)(std::vector<int64_t>&,
                                             const void*,
                                             unsigned int);
using DATUM_Real_conversion_fn = void (*)(std::vector<double>&,
                                          const void*,
                                          unsigned int);

static const std::map<ODBC_SQL_TYPES, DATUM_String_conversion_fn>
    SQLSTRING_TO_DATUM_LOOKUP = {
        {ODBC_SQL_TYPES::ODBC_SQL_VARCHAR,
         &odbc_to_datum<std::string, const simba_char*>},
        {ODBC_SQL_TYPES::ODBC_SQL_CHAR, &odbc_to_datum<std::string, const simba_char*>}};

static const std::map<ODBC_SQL_TYPES, DATUM_Numeric_conversion_fn>
    SQLINTEGRAL_TO_DATUM_LOOKUP = {
        {ODBC_SQL_TYPES::ODBC_SQL_TINYINT, &odbc_to_datum<int64_t, const simba_int32>},
        {ODBC_SQL_TYPES::ODBC_SQL_UTINYINT, &odbc_to_datum<int64_t, const simba_uint32>},
        {ODBC_SQL_TYPES::ODBC_SQL_BIGINT, &odbc_to_datum<int64_t, const simba_int64>},
        {ODBC_SQL_TYPES::ODBC_SQL_UBIGINT, &odbc_to_datum<int64_t, const simba_uint64>},
        {ODBC_SQL_TYPES::ODBC_SQL_INTEGER, &odbc_to_datum<int64_t, const simba_int16>},
        {ODBC_SQL_TYPES::ODBC_SQL_UINTEGER, &odbc_to_datum<int64_t, const simba_uint16>},
        {ODBC_SQL_TYPES::ODBC_SQL_BIT, &odbc_to_datum<int64_t, const simba_uint8>},
        {ODBC_SQL_TYPES::ODBC_SQL_SMALLINT, &odbc_to_datum<int64_t, const simba_int16>},
        {ODBC_SQL_TYPES::ODBC_SQL_USMALLINT,
         &odbc_to_datum<int64_t, const simba_uint16>}};

static const std::map<ODBC_SQL_TYPES, DATUM_Real_conversion_fn> SQLREAL_TO_DATUM_LOOKUP =
    {
        {ODBC_SQL_TYPES::ODBC_SQL_DOUBLE, &odbc_to_datum<double, const simba_double64>},
        {ODBC_SQL_TYPES::ODBC_SQL_FLOAT, &odbc_to_datum<double, const simba_double64>},
        {ODBC_SQL_TYPES::ODBC_SQL_REAL, &odbc_to_datum<double, const simba_double64>},
};

/*Convert Simba TDW structure to struct tm format*/

void init_td(struct tm& target) {
  // Older c++ linux set up doesn't brace initialize.
  target.tm_year = 0;
  target.tm_mon = 0;
  target.tm_mday = 0;
  target.tm_hour = 0;
  target.tm_min = 0;
  target.tm_sec = 0;
  target.tm_isdst = 0;
  target.tm_mday = 0;
  target.tm_wday = 0;
  target.tm_yday = 0;
  return;
}
void tdw_to_tm(const TDWDate& source, struct tm& target) {
  init_td(target);
  target.tm_year = boost::numeric_cast<SQLSMALLINT>(source.Year) - 1900;
  target.tm_mon = boost::numeric_cast<SQLUSMALLINT>(source.Month) - 1;
  target.tm_mday = boost::numeric_cast<SQLUSMALLINT>(source.Day);
}

void tdw_to_tm(const TDWTime& source, struct tm& target) {
  init_td(target);
  target.tm_year = 70;
  target.tm_mon = 0;
  target.tm_mday = 1;
  target.tm_hour = boost::numeric_cast<SQLUSMALLINT>(source.Hour);
  target.tm_min = boost::numeric_cast<SQLUSMALLINT>(source.Minute);
  target.tm_sec = boost::numeric_cast<SQLUSMALLINT>(source.Second);
}

void tdw_to_tm(const TDWTimestamp& source, struct tm& target) {
  init_td(target);
  target.tm_year = boost::numeric_cast<SQLSMALLINT>(source.Year) - 1900;
  target.tm_mon = boost::numeric_cast<SQLUSMALLINT>(source.Month) - 1;
  target.tm_mday = boost::numeric_cast<SQLUSMALLINT>(source.Day);
  target.tm_hour = boost::numeric_cast<SQLUSMALLINT>(source.Hour);
  target.tm_min = boost::numeric_cast<SQLUSMALLINT>(source.Minute);
  target.tm_sec = boost::numeric_cast<SQLUSMALLINT>(source.Second);
}

time_t incorporate_fractional_time(time_t core_time, int64_t fraction, int precision) {
  core_time = boost::numeric_cast<time_t>(core_time * pow(10, precision));
  // convert fraction to seconds.
  fraction = boost::numeric_cast<int64_t>(fraction / pow(10, 9 - precision));
  core_time += fraction;
  return core_time;
}

template <class SIMBA_TM_TYPE>
void odbc_tm_to_datum(std::vector<int64_t>& column,
                      const void* source,
                      unsigned int precision) {
  static_assert(std::is_same<SIMBA_TM_TYPE, TDWTime>::value ||
                    std::is_same<SIMBA_TM_TYPE, TDWDate>::value ||
                    std::is_same<SIMBA_TM_TYPE, TDWTimestamp>::value,
                "Only TDWTime | TDWDate |TDWTimestamp may be used "
                "for this template");
  boost::ignore_unused(precision);
  struct tm temp_tm;
  const SIMBA_TM_TYPE* tdwdate = reinterpret_cast<const SIMBA_TM_TYPE*>(source);
  tdw_to_tm(*tdwdate, temp_tm);
  boost::posix_time::ptime pr = boost::posix_time::ptime_from_tm(temp_tm);
  column.push_back(boost::posix_time::to_time_t(pr));
}

template <>
void odbc_tm_to_datum<TDWTimestamp>(std::vector<int64_t>& column,
                                    const void* source,
                                    unsigned int precision) {
  const TDWTimestamp* tdwtimestamp = reinterpret_cast<const TDWTimestamp*>(source);
  auto fraction = tdwtimestamp->Fraction;
  struct tm temp_tm;
  tdw_to_tm(*tdwtimestamp, temp_tm);
  boost::posix_time::ptime pr = boost::posix_time::ptime_from_tm(temp_tm);
  time_t t = boost::posix_time::to_time_t(pr);
  if (precision != 0) {
    t = incorporate_fractional_time(t, fraction, precision);
  }
  column.push_back(t);
}

using DATUM_Tm_conversion_fn = void (*)(std::vector<int64_t>&, const void*, unsigned int);
static const std::map<ODBC_SQL_TYPES, DATUM_Tm_conversion_fn> SQLTM_TO_DATUM_LOOKUP = {
    {ODBC_SQL_TYPES::ODBC_SQL_DATE, &odbc_tm_to_datum<TDWDate>},
    {ODBC_SQL_TYPES::ODBC_SQL_TYPE_DATE, &odbc_tm_to_datum<TDWDate>},
    {ODBC_SQL_TYPES::ODBC_SQL_TIME, &odbc_tm_to_datum<TDWTime>},
    {ODBC_SQL_TYPES::ODBC_SQL_TYPE_TIME, &odbc_tm_to_datum<TDWTime>},
    {ODBC_SQL_TYPES::ODBC_SQL_TYPE_TIMESTAMP, &odbc_tm_to_datum<TDWTimestamp>},
    {ODBC_SQL_TYPES::ODBC_SQL_TIMESTAMP, &odbc_tm_to_datum<TDWTimestamp>},
};

namespace Omnisci_ODBC {
/*
 * Odbc(Simba) to Datum converter public entry point.  Looks up in each of the maps which
 * contain conversion functions. Called from ULQueryExecutor.cpp  If a conversion function
 * isn't present then that type can not be used in a bind parameter call.
 */

bool odbc_to_datum_converter(TColumn& target, Simba::DSI::IParameterSource* i_param) {
  const void* source = "";
  simba_uint32 source_len = 0;
  if (!i_param->IsNull()) {
    source = i_param->GetInputData(source_len);
  }

  ODBC_SQL_TYPES type = (ODBC_SQL_TYPES)i_param->GetSqlType();
  auto it_str = SQLSTRING_TO_DATUM_LOOKUP.find(type);
  if (it_str != SQLSTRING_TO_DATUM_LOOKUP.end()) {
    (it_str->second)(target.data.str_col, source, source_len);
    return true;
  }

  // If an unsigned integral adjust lookup type.
  ODBC_SQL_TYPES n_type = (ODBC_SQL_TYPES)(i_param->GetSqlType() +
                                           ((i_param->IsUnsigned()) ? SIGNED_OFFSET : 0));
  auto it_n = SQLINTEGRAL_TO_DATUM_LOOKUP.find(n_type);
  if (it_n != SQLINTEGRAL_TO_DATUM_LOOKUP.end()) {
    (it_n->second)(target.data.int_col, source, source_len);
    return true;
  }

  auto it_tm = SQLTM_TO_DATUM_LOOKUP.find(type);
  if (it_tm != SQLTM_TO_DATUM_LOOKUP.end()) {
    (it_tm->second)(target.data.int_col, source, i_param->GetPrecision());
    return true;
  }

  auto it_r = SQLREAL_TO_DATUM_LOOKUP.find(type);
  if (it_r != SQLREAL_TO_DATUM_LOOKUP.end()) {
    (it_r->second)(target.data.real_col, source, i_param->GetPrecision());
    return true;
  }
  return false;
}

}  // namespace Omnisci_ODBC