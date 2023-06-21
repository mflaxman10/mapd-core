#include "utilities.h"
#include <boost/numeric/conversion/cast.hpp>
#include <map>
#include "BadDefaultParamException.h"
#include "gen-cpp/Heavy.h"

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
    : data_type(dT), type_name(lN), char_or_binary_size(cB) {}

SQLTypeDefinition get_type_definition(TDatumType::type type) {
  static const std::map<TDatumType::type, SQLTypeDefinition> typeMap = {
      {TDatumType::SMALLINT, SQLTypeDefinition{SQL_SMALLINT, L"SQLSMALLINT", 5}},
      {TDatumType::INT, SQLTypeDefinition{SQL_INTEGER, L"INTEGER", 10}},
      {TDatumType::BIGINT, SQLTypeDefinition{SQL_BIGINT, L"BIGINT", 20}},
      {TDatumType::FLOAT, SQLTypeDefinition{SQL_FLOAT, L"FLOAT", 15}},
      // Note DECIMAL has to map to SQL_DOUBLE or simba is unable to
      // convert it properly
      {TDatumType::DECIMAL, SQLTypeDefinition{SQL_DOUBLE, L"DECIMAL", 15}},
      {TDatumType::DOUBLE, SQLTypeDefinition{SQL_DOUBLE, L"DOUBLE", 0}},

      // String
      {TDatumType::STR, SQLTypeDefinition{SQL_VARCHAR, L"VARCHAR", 0}},

      // Geo types
      {TDatumType::POLYGON, SQLTypeDefinition{SQL_VARCHAR, L"POLYGON", MAX_VARCHAR_LEN}},
      {TDatumType::MULTILINESTRING,
       SQLTypeDefinition{SQL_VARCHAR, L"MULTILINESTRING", MAX_VARCHAR_LEN}},
      {TDatumType::MULTIPOINT,
       SQLTypeDefinition{SQL_VARCHAR, L"MULTIPOINT", MAX_VARCHAR_LEN}},
      {TDatumType::LINESTRING,
       SQLTypeDefinition{SQL_VARCHAR, L"LINESTRING", MAX_VARCHAR_LEN}},
      {TDatumType::MULTIPOLYGON,
       SQLTypeDefinition{SQL_VARCHAR, L"MULTIPOLYGON", MAX_VARCHAR_LEN}},
      {TDatumType::POINT, SQLTypeDefinition{SQL_VARCHAR, L"POINT", MAX_VARCHAR_LEN}},

      // Date and Time TypesF
      {TDatumType::TIMESTAMP, SQLTypeDefinition{SQL_TYPE_TIMESTAMP, L"TIMESTAMP", 8}},
      {TDatumType::TIME, SQLTypeDefinition{SQL_TYPE_TIME, L"TIME", 8}},
      {TDatumType::DATE, SQLTypeDefinition{SQL_TYPE_DATE, L"DATE", 10}},
      {TDatumType::INTERVAL_DAY_TIME,
       SQLTypeDefinition{SQL_INTERVAL_DAY_TO_SECOND, L"INTERVAL DAY TO SECOND", 0}},
      {TDatumType::INTERVAL_YEAR_MONTH,
       SQLTypeDefinition{SQL_INTERVAL_YEAR_TO_MONTH, L"INTERVAL YEAR MONTH", 0}},
      {TDatumType::BOOL, SQLTypeDefinition{SQL_TINYINT, L"BOOL", 0}},
  };
  // Note could have used the 'at' method, but decided I needed
  // to throw a custom error, rather than a simple out_of_range.
  auto it = typeMap.find(type);
  if (it == typeMap.end()) {
    std::vector<simba_wstring> err;
    err.push_back("Heavy.AI datum type " + std::to_string(type) +
                  " not found in ODBC lookup table.");
    throw Simba::DSI::BadDefaultParamException(L"AttrDataTypeNotRecog", err);
  }
  return it->second;
}

void update_simba_parameter_source(const TColumnType& col,
                                   Simba::DSI::IParameterSource* paramSource) {
  SQLTypeDefinition sD = get_type_definition(col.col_type.type);
  // Set defaults up front and then amend in switch
  paramSource->SetParameterType(Simba::DSI::DSI_PARAM_INPUT);
  paramSource->SetSQLType(sD.data_type);
  paramSource->SetPrecision(boost::numeric_cast<simba_int16>(col.col_type.precision));
  paramSource->SetLength(col.col_type.size);
  switch (col.col_type.type) {
    // all OmniSci numeric types are signed.
    // Simba wants TINYINT to be unsigned and will have
    //  set it that way.
    case TDatumType::TINYINT: {
      paramSource->SetUnsigned(false);
      break;
    }
    case TDatumType::POINT:
    case TDatumType::LINESTRING:
    case TDatumType::POLYGON:
    case TDatumType::MULTIPOLYGON:
    case TDatumType::MULTIPOINT:
    case TDatumType::MULTILINESTRING:
    case TDatumType::STR: {
      paramSource->SetLength(0);
      break;
    }
    case TDatumType::DECIMAL: {
      /* Simba needs DECIMAL to be DOUBLE (which is what will be returned
         by getTypeDefinition), but to unpack to send to the back end
         the correct type is needed.*/
      paramSource->SetSQLType(SQL_DECIMAL);
      paramSource->SetLength((simba_int16)col.col_type.precision);
      paramSource->SetScale((simba_int16)col.col_type.scale);
      break;
    }
    default:
      // Just falling through here relies on getTypeDefinition catching
      // any invald types and throwing.
      break;
  }
}
void update_column_metadata_source(
    const TColumnType& col,
    Simba::UltraLight::ULColumnsMetadataSource::ColumnInfo& info) {
  SQLTypeDefinition sD = get_type_definition(col.col_type.type);
  // TODO use sD to set most of the info fields.
  info.m_dataType = sD.data_type;
  switch (col.col_type.type) {
    case TDatumType::STR: {
      info.m_bufferLength = MAX_VARCHAR_LEN;
      info.m_columnSize = MAX_VARCHAR_LEN;
      info.m_decimalDigits = 0;
      info.m_typeName = "VARCHAR";
      break;
    }
    case TDatumType::SMALLINT: {
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 5;
      info.m_typeName = "SMALLINT";
      break;
    }
    case TDatumType::INT: {
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 10;
      break;
    }
    case TDatumType::BIGINT: {
      info.m_decimalDigits = info.m_bufferLength = 0;
      info.m_columnSize = 20;
      info.m_typeName = "BIGINT";
      break;
    }
    case TDatumType::FLOAT:
    case TDatumType::DOUBLE: {
      info.m_decimalDigits = 15;
      info.m_bufferLength = 0;
      info.m_columnSize = 15;
      info.m_typeName = "FLOAT";
      break;
    }
    case TDatumType::DECIMAL: {
      // Correct SQL_DOUBLE setting for DECIMAL in SQLTypeDefinition table
      info.m_dataType = SQL_DECIMAL;
      info.m_decimalDigits = boost::numeric_cast<simba_int16>(col.col_type.scale);

      info.m_bufferLength = (col.col_type.precision + 2);
      info.m_columnSize = (col.col_type.precision);
      info.m_typeName = "DECIMAL";
      break;
    }
    case TDatumType::TIME: {
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 8;
      info.m_typeName = "TIME";
      break;
    }
    case TDatumType::TIMESTAMP: {
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 19 + col.col_type.precision;
      info.m_decimalDigits = boost::numeric_cast<simba_int16>(col.col_type.precision);
      info.m_typeName = "TIMESTAMP";
      break;
    }
    case TDatumType::DATE: {
      info.m_dataType = SQL_TYPE_DATE;
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 10;
      info.m_typeName = "DATE";
      break;
    }
    case TDatumType::BOOL: {
      // Correct SQL_TINYINT setting for BOOL in SQLTypeDefinition table
      info.m_dataType = SQL_BIT;
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 1;
      info.m_typeName = "BIT";
      break;
    }
    case TDatumType::INTERVAL_YEAR_MONTH: {
      info.m_decimalDigits = 0;
      info.m_bufferLength = info.m_columnSize = 0;
      info.m_typeName = "INTERVAL_YEAR_TO_MONTH";
      break;
    }
    case TDatumType::INTERVAL_DAY_TIME: {
      info.m_decimalDigits = 0;
      info.m_bufferLength = 0;
      info.m_columnSize = 0;
      info.m_typeName = "INTERVAL_DAY_TO_SECOND";
      break;
    }
    case TDatumType::POINT:
    case TDatumType::LINESTRING:
    case TDatumType::POLYGON:
    case TDatumType::MULTIPOLYGON:
    case TDatumType::MULTILINESTRING:
    case TDatumType::MULTIPOINT: {
      info.m_bufferLength = info.m_columnSize = MAX_VARCHAR_LEN;
      info.m_decimalDigits = 0;
      break;
    }
  }
}
