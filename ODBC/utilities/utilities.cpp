#define WIN32_LEAN_AND_MEAN
#include "utilities.h"
#include <boost/numeric/conversion/cast.hpp>
#include <map>
#include "BadDefaultParamException.h"
#include "gen-cpp/OmniSci.h"

void temporal_conversion(const struct tm& source, SQL_TIMESTAMP_STRUCT& target) {
  target.year = boost::numeric_cast<SQLUSMALLINT>(source.tm_year) + 1900;
  target.month = boost::numeric_cast<SQLUSMALLINT>(source.tm_mon) + 1;
  target.day = boost::numeric_cast<SQLUSMALLINT>(source.tm_mday);

  target.hour = boost::numeric_cast<SQLUSMALLINT>(source.tm_hour);
  target.minute = boost::numeric_cast<SQLUSMALLINT>(source.tm_min);
  target.second = boost::numeric_cast<SQLUSMALLINT>(source.tm_sec);
}

void temporal_conversion(const struct tm& source, SQL_TIME_STRUCT& target) {
  target.hour = boost::numeric_cast<SQLUSMALLINT>(source.tm_hour);
  target.minute = boost::numeric_cast<SQLUSMALLINT>(source.tm_min);
  target.second = boost::numeric_cast<SQLUSMALLINT>(source.tm_sec);
}

void temporal_conversion(const struct tm& source, SQL_DATE_STRUCT& target) {
  target.year = boost::numeric_cast<SQLUSMALLINT>(source.tm_year) + 1900;
  target.month = boost::numeric_cast<SQLUSMALLINT>(source.tm_mon) + 1;
  target.day = boost::numeric_cast<SQLUSMALLINT>(source.tm_mday);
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
