#define WIN32_LEAN_AND_MEAN
#include "utilities.h"
#include <boost/numeric/conversion/cast.hpp>
#include <map>
#include "BadDefaultParamException.h"
#include "gen-cpp/OmniSci.h"

namespace {

// Result of division where quot is floored and rem is unsigned.
struct DivUMod {
  int64_t quot;
  int64_t rem;
};

// Requirement: 0 < den
DivUMod divUMod(int64_t num, int64_t den) {
  DivUMod div{num / den, num % den};
  if (div.rem < 0) {
    --div.quot;
    div.rem += den;
  }
  return div;
}

// Requirement: 0 < den.
uint64_t unsignedMod(int64_t num, int64_t den) {
  int64_t mod = num % den;
  if (mod < 0) {
    mod += den;
  }
  return mod;
}

}  // namespace

// Credit: Howard Hinnant for open source datetime calculations.
SQL_TIMESTAMP_STRUCT to_SQL_TIMESTAMP_STRUCT(int64_t timestamp, int precision) {
  // Only precision = 0, 3, 6 and 9 are used.
  constexpr int pow10[10]{
      1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};
  SQL_TIMESTAMP_STRUCT ts;
  if (precision < 0 || 9 < precision) {
    std::vector<simba_wstring> err{
        {std::wstring(L"Invalid precision [" + std::to_wstring(precision) + L"]")}};
    throw Simba::DSI::BadDefaultParamException(L"AttrDataTypeNotRecog", err);
  }
  DivUMod const div_hip = divUMod(timestamp, pow10[precision]);
  DivUMod const div_day = divUMod(div_hip.quot, 24 * 60 * 60);
  DivUMod const div_era = divUMod(div_day.quot - 11017, 146097);
  unsigned const doe = static_cast<unsigned>(div_era.rem);
  unsigned const yoe = (doe - doe / 1460 + doe / 36524 - (doe == 146096)) / 365;
  unsigned const doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned const moy = (5 * doy + 2) / 153;
  ts.year = static_cast<SQLSMALLINT>(2000 + div_era.quot * 400 + yoe + (9 < moy));
  ts.month = static_cast<SQLUSMALLINT>(moy + (9 < moy ? -9 : 3));
  ts.day = static_cast<SQLUSMALLINT>(doy - (153 * moy + 2) / 5 + 1);
  SQLUSMALLINT const minutes = static_cast<SQLUSMALLINT>(div_day.rem / 60);
  ts.second = div_day.rem % 60;
  ts.hour = minutes / 60;
  ts.minute = minutes % 60;
  // fraction is always in nanoseconds
  ts.fraction = static_cast<SQLUINTEGER>(div_hip.rem * pow10[9 - precision]);
  return ts;
}

SQL_TIME_STRUCT to_SQL_TIME_STRUCT(int64_t unixtime) {
  SQL_TIME_STRUCT t;
  unsigned const seconds = static_cast<unsigned>(unsignedMod(unixtime, 24 * 60 * 60));
  SQLUSMALLINT const minutes = static_cast<SQLUSMALLINT>(seconds / 60);
  t.second = seconds % 60;
  t.hour = minutes / 60;
  t.minute = minutes % 60;
  return t;
}

SQL_DATE_STRUCT to_SQL_DATE_STRUCT(int64_t unixtime) {
  SQL_DATE_STRUCT d;
  DivUMod const div_day = divUMod(unixtime, 24 * 60 * 60);
  DivUMod const div_era = divUMod(div_day.quot - 11017, 146097);
  unsigned const doe = static_cast<unsigned>(div_era.rem);
  unsigned const yoe = (doe - doe / 1460 + doe / 36524 - (doe == 146096)) / 365;
  unsigned const doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned const moy = (5 * doy + 2) / 153;
  d.year = static_cast<SQLSMALLINT>(2000 + div_era.quot * 400 + yoe + (9 < moy));
  d.month = static_cast<SQLSMALLINT>(moy + (9 < moy ? -9 : 3));
  d.day = static_cast<SQLSMALLINT>(doy - (153 * moy + 2) / 5 + 1);
  return d;
}

SQLTypeDefinition::SQLTypeDefinition(simba_int16 dT, simba_wstring lN, simba_uint32 cB)
    : dataType(dT), labelName(lN), m_charOrBinarySize(cB) {}

SQLTypeDefinition getTypeDefinition(TDatumType::type type) {
  static const std::map<TDatumType::type, SQLTypeDefinition> typeMap = {
      {TDatumType::SMALLINT, SQLTypeDefinition{SQL_SMALLINT, L"SQLSMALLINT", 5}},
      {TDatumType::INT, SQLTypeDefinition{SQL_INTEGER, L"INTEGER", 10}},
      {TDatumType::BIGINT, SQLTypeDefinition{SQL_BIGINT, L"BIGINT", 20}},
      {TDatumType::FLOAT, SQLTypeDefinition{SQL_FLOAT, L"FLOAT", 15}},
      // Note DECIMAL has to map to SQL_DOUBLE or simba is unable to
      // convert it properly
      {TDatumType::DECIMAL, SQLTypeDefinition{SQL_DOUBLE, L"DECIMAL", 15}},
      {TDatumType::DOUBLE, SQLTypeDefinition{SQL_DOUBLE, L"DOUBLE", 0}},
      {TDatumType::STR, SQLTypeDefinition{SQL_VARCHAR, L"VARCHAR", 0}},
      {TDatumType::POLYGON, SQLTypeDefinition{SQL_VARCHAR, L"POLYGON", MAX_VARCHAR_LEN}},
      {TDatumType::LINESTRING,
       SQLTypeDefinition{SQL_VARCHAR, L"LINESTRING", MAX_VARCHAR_LEN}},
      {TDatumType::MULTIPOLYGON,
       SQLTypeDefinition{SQL_VARCHAR, L"MULTIPOLYGON", MAX_VARCHAR_LEN}},
      {TDatumType::POINT, SQLTypeDefinition{SQL_VARCHAR, L"POINT", MAX_VARCHAR_LEN}},
      {TDatumType::TIMESTAMP, SQLTypeDefinition{SQL_TYPE_TIMESTAMP, L"TIMESTAMP", 8}},
      {TDatumType::TIME, SQLTypeDefinition{SQL_TYPE_TIME, L"TIME", 8}},
      {TDatumType::DATE, SQLTypeDefinition{SQL_TYPE_DATE, L"DATE", 10}},
      {TDatumType::BOOL, SQLTypeDefinition{SQL_TINYINT, L"BOOL", 0}},
      {TDatumType::INTERVAL_DAY_TIME,
       SQLTypeDefinition{SQL_INTERVAL_DAY_TO_SECOND, L"INTERVAL DAY TO SECOND", 0}},
      {TDatumType::INTERVAL_YEAR_MONTH,
       SQLTypeDefinition{SQL_INTERVAL_YEAR_TO_MONTH, L"INTERVAL YEAR MONTH", 0}},
  };
  // Note could have used the 'at' method, but decided I needed
  // to throw a custom error, rather than a simple out_of_range.
  auto it = typeMap.find(type);
  if (it == typeMap.end()) {
    std::vector<simba_wstring> err;
    err.push_back("Param type not allowed in prepare statement");
    throw Simba::DSI::BadDefaultParamException(L"AttrDataTypeNotRecog", err);
  }
  return it->second;
}
