// =================================================================================================
///  @file ULResultSet.cpp
///
///  Implementation of the class ULResultSet
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#include "ULResultSet.h"
#include <cmath>
#include "BadColumnException.h"
#include "DSIColumnMetadata.h"
#include "DSIResultSetColumn.h"
#include "DSITypeUtilities.h"
#include "ILogger.h"
#include "NumberConverter.h"
#include "SqlData.h"
#include "SqlTypeMetadata.h"
#include "SqlTypeMetadataFactory.h"
#ifndef _WIN32
#include <termios.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#else
#include "boost/date_time/posix_time/posix_time.hpp"
#endif
#include <boost/numeric/conversion/cast.hpp>
#include "utilities/utilities.h"

using namespace Simba::UltraLight;
using namespace Simba::DSI;
std::pair<time_t, long> adjust_time(time_t t, int precision);

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULResultSet::ULResultSet(ILogger* in_log, TRowSet in_rows)
    : DSISimpleResultSet(), m_log(in_log) {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "ULResultSet");

  m_mapd_rows = in_rows;

  // Your implementation of DSISimpleResultSet will simply maintain a handle to the cursor
  // created on your SQL-enabled data source. This class will delegate MoveToNextRow()
  // calls to your data source and will retrieve the next row of data at that time.
  InitializeColumns();
  InitializeData();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ULResultSet::~ULResultSet() {
  ;  // Do nothing.
}

////////////////////////////////////////////////////////////////////////////////////////////////////
simba_unsigned_native ULResultSet::GetRowCount() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "GetRowCount");

  // Return ROW_COUNT_UNKNOWN if HasRowCount() returns false.
  return m_mapd_rows.rows.size();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
IColumns* ULResultSet::GetSelectColumns() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "GetSelectColumns");
  return &m_columns;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULResultSet::HasRowCount() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "HasRowCount");
  if (m_mapd_rows.rows.size() > 0) {
    return true;
  } else {
    return false;
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULResultSet::RetrieveData(simba_uint16 in_column,
                               SqlData* in_data,
                               simba_signed_native in_offset,
                               simba_signed_native in_maxSize) {
  DEBUG_ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "RetrieveData");

#ifdef _WIN32
  boost::posix_time::ptime pt;
#endif

  // SqlData is a container class for the internal types that map to the SQL types. The
  // type that is contained is determined by the SQL type that was indicated for each
  // column as defined by the metadata returned by GetSelectColumns() for the result set.
  // See SqlData.h for a list of the contained types and how they map to the SQL types. To
  // indicate NULL data, call in_data->SetNull(true).

  if (m_rowItr->cols[in_column].is_null) {
    in_data->SetNull(true);
    return false;
  }
  /*
  std::cout << "int val : "  << m_rowItr->cols[in_column].val.int_val << std::endl;
  std::cout << "str val : " << m_rowItr->cols[in_column].val.str_val << std::endl;
  std::cout << "real val : " << m_rowItr->cols[in_column].val.real_val << std::endl;
  if (m_rowItr->cols[in_column].val.arr_val.size() > 0)
      std::cout << "arr val : " << m_rowItr->cols[in_column].val.arr_val[0] << std::endl;

  SqlTypeMetadata *mData = in_data->GetMetadata();
  std::cout << "C type: " << mData->GetVerboseType() << " SQL Type: " <<
  mData->GetSqlType() << std::endl;
  */
  TDatumVal datumVal = m_rowItr->cols[in_column].val;

  switch (m_colItr[in_column].col_type.type) {
    case TDatumType::BOOL:
      *reinterpret_cast<simba_uint8*>(in_data->GetBuffer()) =
          static_cast<const simba_int8>(datumVal.int_val);
      return false;
    case TDatumType::SMALLINT:
      *reinterpret_cast<simba_int16*>(in_data->GetBuffer()) =
          static_cast<const simba_int16>(datumVal.int_val);
      return false;
    case TDatumType::INT:
      *reinterpret_cast<simba_int32*>(in_data->GetBuffer()) =
          static_cast<const simba_int32>(datumVal.int_val);
      return false;
    case TDatumType::BIGINT:
      *reinterpret_cast<simba_int64*>(in_data->GetBuffer()) =
          static_cast<const simba_int64>(datumVal.int_val);
      return false;
    case TDatumType::FLOAT:
    case TDatumType::DOUBLE:
    case TDatumType::DECIMAL:
      *reinterpret_cast<simba_double64*>(in_data->GetBuffer()) =
          static_cast<const simba_double64>(datumVal.real_val);
      return false;
    case TDatumType::POLYGON:
    case TDatumType::MULTIPOLYGON:
    case TDatumType::POINT:
    case TDatumType::LINESTRING:
    case TDatumType::STR: {
      // This utility function will automatically handle chunking data back if the amount
      // of data in the column exceeds the amount of data requested, which will result in
      // multiple calls to retrieve the data with increasing offsets.
      simba_wstring wstr = wstr.CreateFromUTF8(simba_string(datumVal.str_val));

      return DSITypeUtilities::OutputWVarCharStringData(
          wstr, in_data, in_offset, in_maxSize);
    }
    case TDatumType::TIME: {
      SQL_TIME_STRUCT sts;
      std::tm tm_struct;
      time_t t = datumVal.int_val;
#ifdef _WIN32
      pt = boost::posix_time::from_time_t(t);
      tm_struct = boost::posix_time::to_tm(pt);
#else
      gmtime_r(&t, &tm_struct);
#endif
      temporal_conversion(tm_struct, sts);
      memcpy(in_data->GetBuffer(), &sts, sizeof(SQL_TIME_STRUCT));
      return false;
    }
    case TDatumType::TIMESTAMP: {
      SQL_TIMESTAMP_STRUCT stmp;
      std::tm tm_struct;
      time_t t = datumVal.int_val;

      int p = m_mapd_rows.row_desc[in_column].col_type.precision;
      std::pair<time_t, long> adjusted = adjust_time(t, p);

#ifdef _WIN32
      pt = boost::posix_time::from_time_t(adjusted.first);
      tm_struct = boost::posix_time::to_tm(pt);
#else
      gmtime_r(&adjusted.first, &tm_struct);
#endif
      temporal_conversion(tm_struct, stmp);
      stmp.fraction = adjusted.second;
      memcpy(in_data->GetBuffer(), &stmp, sizeof(SQL_TIMESTAMP_STRUCT));
      return false;
    }
    case TDatumType::DATE: {
      SQL_DATE_STRUCT dts;
      std::tm tm_struct;
      time_t t = datumVal.int_val;
#ifdef _WIN32
      pt = boost::posix_time::from_time_t(t);
      tm_struct = boost::posix_time::to_tm(pt);
#else
      gmtime_r(&t, &tm_struct);
#endif
      temporal_conversion(tm_struct, dts);
      memcpy(in_data->GetBuffer(), &dts, sizeof(SQL_DATE_STRUCT));
      return false;
    }
    case TDatumType::INTERVAL_DAY_TIME:
    case TDatumType::INTERVAL_YEAR_MONTH:
    default: {
      // This shouldn't happen as this will be detected in the ODBC layer, however for
      // safety put an exception here.
      DSITHROWEX1(BadColumnException,
                  L"InvalidColumnNum",
                  NumberConverter::ConvertInt32ToWString(in_column));
    }
  }
}

std::pair<time_t, long> adjust_time(time_t t, int precision) {
  unsigned int scale = 0;
  unsigned int rescale = 0;
  switch (precision) {
    case 0:
      return std::pair<time_t, long>(t, 0);
    case 3:
      scale = 1000;
      rescale = 1000000;
      break;
    case 6:
      scale = 1000000;
      rescale = 1000;
      break;
    case 9:
      scale = 1000000000;
      rescale = 1;
      break;
    default:
      throw std::invalid_argument("precision");
  }
#ifdef WIN32
  long fraction = abs(t) % scale;
#else
  long fraction = labs(t) % scale;
#endif
  if (t < 0)
    fraction = -fraction;
  // standardise fraction
  fraction = (fraction + scale) % scale;
  // rescale to precision unit
  fraction *= rescale;
  t /= scale;
  t -= (t <= 0 && fraction != 0) ? 1 : 0;
  return std::pair<time_t, long>(t, fraction);
}
// Protected
// =======================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULResultSet::DoCloseCursor() {
  ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "DoCloseCursor");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULResultSet::MoveToNextRow() {
  DEBUG_ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "MoveToNextRow");

  if (0 == GetCurrentRow()) {
    // m_rowItr = m_data.begin();
    m_rowItr = m_mapd_rows.rows.begin();
  } else {
    ++m_rowItr;
  }

  return (m_rowItr < m_mapd_rows.rows.end());
}

// Private
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULResultSet::InitializeColumns() {
  DEBUG_ENTRANCE_LOG(m_log, "OmniSci::ODBCDriver", "ULResultSet", "InitializeColumns");

  simba_int32 colNumber = 0;
  for (const auto& mapd_column : m_mapd_rows.row_desc) {
    ++colNumber;
    // Set up column metadata and type info and add a column
    DSIColumnMetadata* colMetadata = new DSIColumnMetadata;
    colMetadata->m_autoUnique = false;
    colMetadata->m_caseSensitive = false;
    colMetadata->m_name = mapd_column.col_name;
    colMetadata->m_tableName = "";
    colMetadata->m_schemaName = "";
    colMetadata->m_catalogName = "";
    colMetadata->m_unnamed = false;
    colMetadata->m_charOrBinarySize = 0;
    colMetadata->m_nullable = mapd_column.col_type.nullable ? DSI_NULLABLE : DSI_NO_NULLS;
    colMetadata->m_searchable = DSI_SEARCHABLE;
    colMetadata->m_updatable = DSI_READWRITE_UNKNOWN;

    SQLTypeDefinition sD = getTypeDefinition(mapd_column.col_type.type);

    colMetadata->m_label = sD.labelName;
    if (sD.m_charOrBinarySize != 0) {
      colMetadata->m_charOrBinarySize = sD.m_charOrBinarySize;
    }
    SqlTypeMetadata* sqlMeta =
        SqlTypeMetadataFactorySingleton::GetInstance()->CreateNewSqlTypeMetadata(
            sD.dataType);
    switch (sD.dataType) {
      case SQL_TYPE_DATE:
      case SQL_TYPE_TIME:
      case SQL_INTEGER:
      case SQL_BIGINT:
      case SQL_SMALLINT: {
        sqlMeta->SetColumnSize(sD.m_charOrBinarySize);
        break;
      }
      case SQL_VARCHAR: {
        sqlMeta->SetColumnSize(MAX_VARCHAR_LEN);
        sqlMeta->SetLengthOrIntervalPrecision(MAX_VARCHAR_LEN);
        break;
      }
      case SQL_DECIMAL: {
        sqlMeta->SetColumnSize(
            boost::numeric_cast<simba_int16>(mapd_column.col_type.precision));
        sqlMeta->SetScale(boost::numeric_cast<simba_int16>(mapd_column.col_type.scale));
        sqlMeta->SetPrecision(
            boost::numeric_cast<simba_int16>(mapd_column.col_type.precision));
        break;
      }
      case SQL_FLOAT:
      case SQL_DOUBLE: {
        sqlMeta->SetColumnSize(sD.m_charOrBinarySize);
        sqlMeta->SetPrecision(15);
        break;
      }
      case SQL_TYPE_TIMESTAMP: {
        sqlMeta->SetPrecision(
            boost::numeric_cast<simba_int16>(mapd_column.col_type.precision));
        if (mapd_column.col_type.precision != 0) {
          sqlMeta->SetColumnSize(19 + 1 + mapd_column.col_type.precision);
        } else {
          sqlMeta->SetColumnSize(19);
        }
        sqlMeta->SetScale(boost::numeric_cast<simba_int16>(mapd_column.col_type.scale));
        break;
      }
    }
    DSIResultSetColumn* rcolumn = new DSIResultSetColumn(sqlMeta, colMetadata);

    m_columns.AddColumn(rcolumn);
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULResultSet::InitializeData() {
  m_colItr = m_mapd_rows.row_desc.begin();
}
