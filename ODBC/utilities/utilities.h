#pragma once
#if _WIN32
#include <Windows.h>
#endif
#include <sql.h>
#include <time.h>
#include "UltraLight.h"

SQL_TIMESTAMP_STRUCT to_SQL_TIMESTAMP_STRUCT(int64_t timestamp, int precision);
SQL_TIME_STRUCT to_SQL_TIME_STRUCT(int64_t unixtime);
SQL_DATE_STRUCT to_SQL_DATE_STRUCT(int64_t unixtime);

struct SQLTypeDefinition {
  SQLTypeDefinition(simba_int16 dT, simba_wstring lN, simba_uint32 cB);
  simba_int16 dataType = 0;
  simba_wstring labelName;
  simba_uint32 m_charOrBinarySize;
};

SQLTypeDefinition getTypeDefinition(TDatumType::type type);
