#pragma once
#if _WIN32
#include <Windows.h>
#endif
#include <sql.h>
#include <time.h>
#include "IParameterSource.h"
#include "UltraLight.h"
namespace Omnisci_ODBC {
bool odbc_to_datum_converter(TColumn& target, Simba::DSI::IParameterSource* iParam);
}
