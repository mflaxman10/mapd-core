#pragma once
#if _WIN32
#include <Windows.h>
#endif
#include <sql.h>
#include <time.h>
#include "UltraLight.h"

void temporal_conversion(const struct tm& source, SQL_TIMESTAMP_STRUCT& target);
void temporal_conversion(const struct tm& source, SQL_TIME_STRUCT& target);
void temporal_conversion(const struct tm& source, SQL_DATE_STRUCT& target);

struct SQLTypeDefinition {
  SQLTypeDefinition(simba_int16 dT, simba_wstring lN, simba_uint32 cB);
  simba_int16 dataType = 0;
  simba_wstring labelName;
  simba_uint32 m_charOrBinarySize;
};

SQLTypeDefinition getTypeDefinition(TDatumType::type type);
