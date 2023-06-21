#pragma once
#if _WIN32
#include <Windows.h>
#endif
#include <sql.h>
#include <time.h>
#include "IParameterSource.h"
#include "ULColumnsMetadataSource.h"
#include "UltraLight.h"
// namespace heavyai_odbc {
SQL_TIMESTAMP_STRUCT to_SQL_TIMESTAMP_STRUCT(int64_t timestamp, int precision);
SQL_TIME_STRUCT to_SQL_TIME_STRUCT(int64_t unixtime);
SQL_DATE_STRUCT to_SQL_DATE_STRUCT(int64_t unixtime);

struct SQLTypeDefinition {
  SQLTypeDefinition(simba_int16 dT, simba_wstring lN, simba_uint32 cB);
  simba_int16 data_type = 0;
  simba_wstring type_name;
  simba_uint32 char_or_binary_size;
  simba_int32 column_size;
};

SQLTypeDefinition get_type_definition(TDatumType::type type);
void update_simba_parameter_source(const TColumnType& columnType,
                                   Simba::DSI::IParameterSource* paramSource);

void update_column_metadata_source(
    const TColumnType& columnType,
    Simba::UltraLight::ULColumnsMetadataSource::ColumnInfo& info);
