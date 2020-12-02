//==================================================================================================
///  @file ULDSNConfiguration.cpp
///
///  Implementation of the class ULDSNConfiguration.
///
///  Copyright (C) 2014 Simba Technologies Incorporated.
//==================================================================================================

#include "ULDSNConfiguration.h"

#include "AutoArrayPtr.h"
#include "ConfigurationReader.h"
#include "DSIFileLogger.h"
#include "NumberConverter.h"
#include "SimbaSettingReaderConstants.h"
#include "ULDialogConsts.h"
#include "ULSetupException.h"

#include <odbcinst.h>

using namespace Simba::UltraLight;
using namespace Simba::DSI;
using namespace std;

// Static
// =========================================================================================
static const simba_wstring DSN_CONFIG_KEY_DSN(L"DSN");
static const simba_wstring DSN_CONFIG_KEY_DRIVER(L"Driver");
#define BYTES_PER_MB 1048576U

// Macros
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
/// @brief Retrieve the specified value from the configurations.
///
/// @param key      The key to look up in the configurations.
////////////////////////////////////////////////////////////////////////////////////////////////////
#define GET_VALUE(key)                                                \
  {                                                                   \
    ConfigurationMap::const_iterator itr = m_configuration.find(key); \
    if (itr == m_configuration.end()) {                               \
      return s_emptyVal;                                              \
    }                                                                 \
    return itr->second;                                               \
  }

// Helpers
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
/// @brief Get a driver registry value.
///
/// @param in_key                   The key of the value to get. (NOT OWN)
/// @param in_default               The default value to use if the key isn't present.
///                                 (NOT OWN)
///
/// @return The value fetched from the driver registry.
////////////////////////////////////////////////////////////////////////////////////////////////////
simba_wstring GetDriverRegistryValue(const simba_char* in_key,
                                     const simba_char* in_default) {
  simba_wstring path(L"SOFTWARE\\");
  path += DRIVER_WINDOWS_BRANDING;
  path += L"\\Driver";

  // Load the driver registry value via the Configuration reader.
  ConfigurationReader reader;
  SectionConfigMap configMap;
  reader.LoadConfiguration(configMap, L"HKEY_LOCAL_MACHINE", path);

  SectionConfigMap::iterator itr = configMap.find(in_key);
  if (configMap.end() == itr) {
    // Return the default value if the value isn't found.
    return in_default;
  }

  return itr->second.GetWStringValue();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
/// @brief Set a driver value in the registry.
///
/// @param in_key                   The key of the value to set. (NOT OWN)
/// @param in_value                 The value to set in the registry.
////////////////////////////////////////////////////////////////////////////////////////////////////
void SetDriverRegistryValue(const simba_char* in_key, const simba_wstring& in_value) {
  simba_wstring path(L"SOFTWARE\\");
  path += DRIVER_WINDOWS_BRANDING;
  path += L"\\Driver";
  std::wstring wPath = path.GetAsPlatformWString();

  // Open the registry key.
  HKEY key;
  if (RegCreateKey(HKEY_LOCAL_MACHINE, wPath.c_str(), &key)) {
    throw ULSetupException(ULSetupException::CFG_DLG_ERROR_REGISTRY_WRITE);
  }

  // Write the value.
  std::wstring setting = simba_wstring(in_key).GetAsPlatformWString();
  std::wstring value = in_value.GetAsPlatformWString();
  DWORD valueLength = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
  if (RegSetValueEx(key,
                    setting.c_str(),
                    0,
                    REG_SZ,
                    reinterpret_cast<const BYTE*>(value.c_str()),
                    valueLength)) {
    RegCloseKey(key);
    throw ULSetupException(ULSetupException::CFG_DLG_ERROR_REGISTRY_WRITE);
  }

  RegCloseKey(key);
}

// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
ULDSNConfiguration::ULDSNConfiguration(const simba_wstring& in_driverDescription,
                                       ILogger* in_logger)
    : m_driver(in_driverDescription), m_logger(in_logger), m_configType(CT_NEW_DSN) {
  assert(m_logger);
  m_logger->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULDSNConfiguration", "ULDSNConfiguration");
}

////////////////////////////////////////////////////////////////////////////////////////////////////
ConfigType ULDSNConfiguration::GetConfigType() const {
  return m_configType;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetDescription() const {
  GET_VALUE(DESC_KEY);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetDriver() const {
  return m_driver;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetDSN() const {
  GET_VALUE(DSN_CONFIG_KEY_DSN);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
/*const simba_wstring& ULDSNConfiguration::GetLanguage() const
{
    GET_VALUE(UL_LNG_KEY);
}
*/

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetLogLevel() const {
  GET_VALUE(SETTING_LOGLEVEL);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetLogMaxNum() const {
  GET_VALUE(SETTING_LOGFILECOUNT);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetLogMaxSize() const {
  GET_VALUE(SETTING_LOGFILESIZE);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetLogPath() const {
  GET_VALUE(SETTING_LOGPATH);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetUser() const {
  GET_VALUE(UL_UID_KEY);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetPassword() const {
  GET_VALUE(UL_PWD_KEY);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetServer() const {
  GET_VALUE(UL_SERVER_KEY);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetPort() const {
  GET_VALUE(UL_PORT_KEY);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetDatabase() const {
  GET_VALUE(UL_DATABASE_KEY);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetMaxRows() const {
  GET_VALUE(UL_MAX_ROWS_KEY);
}
////////////////////////////////////////////////////////////////////////////////////////////////////
const simba_wstring& ULDSNConfiguration::GetConnectionTimeout() const {
  GET_VALUE(UL_CONNECTION_TIMEOUT_KEY);
}
const simba_wstring ULDSNConfiguration::GetAllowAnonymousServer() const {
  GET_VALUE(UL_ALLOW_ANONYMOUS_SERVER);
}
const simba_wstring& ULDSNConfiguration::GetCACertPath() const {
  GET_VALUE(UL_SERVER_CA_CERT_KEY);
}
const simba_wstring& ULDSNConfiguration::GetProtocol() const {
  GET_VALUE(UL_PROTOCOL_KEY);
}
const simba_wstring& ULDSNConfiguration::GetAllowQuoteTextEscape() const {
  GET_VALUE(UL_ALLOW_QUOTE_TEXT_ESCAPE);
}

const simba_wstring& ULDSNConfiguration::GetUseSchemaPlaceHolder() const {
  GET_VALUE(UL_REMOVE_SCHEMA_PLACEHOLDER);
}

const simba_wstring& ULDSNConfiguration::GetAllowLFTextEscape() const {
  GET_VALUE(UL_ALLOW_LF_TEXT_ESCAPE);
}

const simba_wstring& ULDSNConfiguration::GetAllowSqlPrepare() const {
  GET_VALUE(UL_ALLOW_SQLPREPARE);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::Load(const simba_wstring& in_attributeString, bool in_isNewDsn) {
  m_logger->LogFunctionEntrance("OmniSci::ODBCDriver", "ULDSNConfiguration", "Load");

  m_configType = (in_isNewDsn) ? CT_NEW_DSN : CT_EXISTING_DSN;

  // Loading the defaults will also load the logging properties.
  LoadDefaults();

  // NOTE: only DSN attribute is set.
  ParseDSNAttribute(in_attributeString);
  wstring dsn = GetDSN().GetAsPlatformWString();

  if (FALSE == SQLValidDSNW(dsn.c_str())) {
    throw ULSetupException(ULSetupException::CFG_DLG_ERROR_INVALID_KEYWORD_VALUE);
  }

  if (!dsn.empty()) {
    wstring defaultValue;
    AutoArrayPtr<wchar_t> keyBuf(4096);
    simba_int32 keyBufLen = 0;

    // Choose 32KB as max size to ensure the loop will always terminate.
    while (keyBuf.GetLength() < SIMBA_INT16_MAX) {
      keyBufLen = SQLGetPrivateProfileStringW(
          dsn.c_str(),           // The DSN or Driver to check.
          NULL,                  // NULL means get key names in this DSN or Driver.
          defaultValue.c_str(),  // Default value of empty string is unused for the case
                                 // where getting key names.
          keyBuf.Get(),          // Buffer to store key names in.
          static_cast<simba_int32>(keyBuf.GetLength()),  // Length of the buffer.
          L"odbc.ini");  // Section/filename to get the keys/values from (ODBC.INI or
                         // ODBCINST.INI).

      if (keyBufLen >= static_cast<simba_int32>(keyBuf.GetLength() - 1)) {
        // SQLGetPrivateProfileString returns bufLen - 1 if it fills the buffer
        // completely. In this case, loop and retry with a larger buffer to see if it has
        // more keys.
        keyBuf.Attach(new wchar_t[keyBuf.GetLength() * 2], keyBuf.GetLength() * 2);
      } else {
        break;
      }
    }

    if (keyBufLen > 0) {
      // Use 4096 as initial buffer length.
      AutoArrayPtr<wchar_t> valBuf(4096);
      simba_int32 valBufLen = 0;

      wchar_t* keyNamePtr = keyBuf.Get();

      while (*keyNamePtr) {
        // Null terminate the empty buffer in case no characters are copied into it.
        *valBuf.Get() = '\0';

        while (valBuf.GetLength() < SIMBA_INT16_MAX) {
          valBufLen = SQLGetPrivateProfileStringW(
              dsn.c_str(),           // The DSN to check.
              keyNamePtr,            // Get a value for a particular key
              defaultValue.c_str(),  // Default value of empty string is unused because we
                                     // know the key must exist.
              valBuf.Get(),          // Buffer to store the value in.
              static_cast<simba_int32>(valBuf.GetLength()),  // Length of the buffer.
              L"odbc.ini");  // Section/filename to get the keys/values from (ODBC.INI or
                             // ODBCINST.INI).

          if (valBufLen >= static_cast<simba_int32>(valBuf.GetLength() - 1)) {
            // SQLGetPrivateProfileString returns bufLen - 1 if it fills the buffer
            // completely. In this case, loop and retry with a larger buffer
            valBuf.Attach(new wchar_t[valBuf.GetLength() * 2], valBuf.GetLength() * 2);
          } else {
            break;
          }
        }

        simba_wstring keyName(keyNamePtr);
        // Don't override passed in attribute values.
        m_configuration.insert(make_pair(keyName, simba_wstring(valBuf.Get())));
        keyNamePtr += keyName.GetLength() + 1;
      }
    }
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::LoadConnectionSettings(
    const DSIConnSettingRequestMap& in_connectionSettings) {
  ENTRANCE_LOG(
      m_logger, "OmniSci::ODBCDriver", "ULDSNConfiguration", "LoadConnectionSettings");

  m_configuration.clear();

  for (DSIConnSettingRequestMap::const_iterator itr = in_connectionSettings.begin();
       itr != in_connectionSettings.end();
       ++itr) {
    m_configuration.insert(
        ConfigurationMap::value_type(itr->first, itr->second.GetWStringValue()));
  }

  m_configType = CT_CONNECTION;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::LoadDefaults() {
  m_logger->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULDSNConfiguration", "LoadDefaults");

  m_configuration[DSN_CONFIG_KEY_DRIVER] = m_driver;

  // Load the proper logging properties even if this is new.
  LoadLoggingProperties();
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::RetrieveConnectionSettings(
    DSIConnSettingRequestMap& out_connectionSettings) {
  ENTRANCE_LOG(m_logger,
               "OmniSci::ODBCDriver",
               "ULDSNConfiguration",
               "RetrieveConnectionSettings");

  out_connectionSettings.clear();

  for (ConfigurationMap::const_iterator itr = m_configuration.begin();
       itr != m_configuration.end();
       ++itr) {
    out_connectionSettings.insert(
        DSIConnSettingRequestMap::value_type(itr->first, itr->second));
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::Save() {
  m_logger->LogFunctionEntrance("OmniSci::ODBCDriver", "ULDSNConfiguration", "Save");

  // Add data source to the system information.
  // If the data source specification section already exists, SQLWriteDSNToIni removes the
  // old section before creating the new one.
  const wstring dsn = GetDSN().GetAsPlatformWString();
  const wstring driver = GetDriver().GetAsPlatformWString();

  if (SQLWriteDSNToIniW(dsn.c_str(), driver.c_str())) {
    // Write the configuration settings to odbc.ini.
    for (ConfigurationMap::iterator itr = m_configuration.begin();
         itr != m_configuration.end();
         ++itr) {
      if (itr->first.IsEqual(SETTING_LOGLEVEL, false) ||
          itr->first.IsEqual(SETTING_LOGPATH, false) ||
          itr->first.IsEqual(SETTING_LOGFILECOUNT, false) ||
          itr->first.IsEqual(SETTING_LOGFILESIZE, false) ||
          itr->first.IsEqual(DSN_CONFIG_KEY_DSN, false)) {
        // Don't write the DSN, or logging settings.
        continue;
      }

      wstring key = itr->first.GetAsPlatformWString();
      if (key.empty()) {
        // Remove this value from odbc.ini.
        SQLWritePrivateProfileStringW(dsn.c_str(), key.c_str(), NULL, L"ODBC.INI");

        continue;
      }

      wstring value = itr->second.GetAsPlatformWString();

      if (!SQLWritePrivateProfileStringW(
              dsn.c_str(), key.c_str(), value.c_str(), L"ODBC.INI")) {
        // An error occurred.
        throw ULSetupException(ULSetupException::CFG_DLG_ERROR_REQUEST_FAILED);
      }
    }

    // Write out the logging settings.
    SetDriverRegistryValue(SETTING_LOGLEVEL, GetLogLevel());
    SetDriverRegistryValue(SETTING_LOGPATH, GetLogPath());
    SetDriverRegistryValue(SETTING_LOGFILECOUNT, GetLogMaxNum());

    // Convert from MB to bytes.
    simba_uint32 size = NumberConverter::ConvertWStringToUInt32(GetLogMaxSize());
    SetDriverRegistryValue(SETTING_LOGFILESIZE,
                           NumberConverter::ConvertToWString(size * BYTES_PER_MB));
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetDescription(const simba_wstring& in_description) {
  m_configuration[DESC_KEY] = in_description;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetDSN(const simba_wstring& in_dsn) {
  if ((CT_CONNECTION == m_configType) && in_dsn.IsEmpty()) {
    // Don't do any validation if only doing a connection dialog as the DSN doesn't
    // matter.
    return;
  }

  wstring dsnWstr = in_dsn.GetAsPlatformWString();

  if (SQLValidDSNW(dsnWstr.c_str())) {
    m_configuration[DSN_CONFIG_KEY_DSN] = in_dsn;
  } else {
    throw ULSetupException(ULSetupException::CFG_DLG_ERROR_REQUEST_FAILED);
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
/*
void ULDSNConfiguration::SetLanguage(const simba_wstring& in_language)
{
    m_configuration[UL_LNG_KEY] = in_language;
}
*/

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetLogLevel(const simba_wstring& in_level) {
  m_configuration[SETTING_LOGLEVEL] = in_level;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetLogMaxNum(const simba_wstring& in_maxNum) {
  try {
    if (!in_maxNum.IsEmpty()) {
      NumberConverter::ConvertWStringToUInt32(in_maxNum);
    }

    m_configuration[SETTING_LOGFILECOUNT] = in_maxNum;
  } catch (ErrorException&) {
    throw ULSetupException(ULSetupException::CFG_DLG_ERROR_INVALID_MAX_LOG_NUM);
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetLogMaxSize(const simba_wstring& in_maxSize) {
  try {
    if (!in_maxSize.IsEmpty() &&
        (4096 < NumberConverter::ConvertWStringToUInt16(in_maxSize))) {
      // Restrict the size of the log files to 4096 MB, since the log rotation code will
      // simply clamp to this size anyway.
      throw ULSetupException(ULSetupException::CFG_DLG_ERROR_INVALID_MAX_LOG_SIZE);
    }

    m_configuration[SETTING_LOGFILESIZE] = in_maxSize;
  } catch (ErrorException&) {
    throw ULSetupException(ULSetupException::CFG_DLG_ERROR_INVALID_MAX_LOG_SIZE);
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetLogPath(const simba_wstring& in_path) {
  m_configuration[SETTING_LOGPATH] = in_path;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetPassword(const simba_wstring& in_pwd) {
  m_configuration[UL_PWD_KEY] = in_pwd;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetUser(const simba_wstring& in_user) {
  m_configuration[UL_UID_KEY] = in_user;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetServer(const simba_wstring& in_server) {
  m_configuration[UL_SERVER_KEY] = in_server;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetPort(const simba_wstring& in_port) {
  m_configuration[UL_PORT_KEY] = in_port;
}
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetDatabase(const simba_wstring& in_database) {
  m_configuration[UL_DATABASE_KEY] = in_database;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetMaxRows(const simba_wstring& in_maxRows) {
  m_configuration[UL_MAX_ROWS_KEY] = in_maxRows;
}
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::SetConnectionTimeout(const simba_wstring& in_connectionTimeout) {
  m_configuration[UL_CONNECTION_TIMEOUT_KEY] = in_connectionTimeout;
}
void ULDSNConfiguration::SetAllowAnonymousServer(const simba_wstring& allowAnonymous) {
  m_configuration[UL_ALLOW_ANONYMOUS_SERVER] = allowAnonymous;
}
void ULDSNConfiguration::SetCACertPath(const simba_wstring& ca_cert_path) {
  m_configuration[UL_SERVER_CA_CERT_KEY] = ca_cert_path;
}
void ULDSNConfiguration::SetProtocol(const simba_wstring& protocol) {
  m_configuration[UL_PROTOCOL_KEY] = protocol;
}
void ULDSNConfiguration::SetAllowQuoteTextEscape(
    const simba_wstring& allow_quote_text_escape) {
  m_configuration[UL_ALLOW_QUOTE_TEXT_ESCAPE] = allow_quote_text_escape;
}
void ULDSNConfiguration::SetAllowSchemaPlaceHolder(
    const simba_wstring& remove_schema_placeholder) {
  m_configuration[UL_REMOVE_SCHEMA_PLACEHOLDER] = remove_schema_placeholder;
}
void ULDSNConfiguration::SetAllowLFTextEscape(const simba_wstring& allow_lf_text_escape) {
  m_configuration[UL_ALLOW_LF_TEXT_ESCAPE] = allow_lf_text_escape;
}
void ULDSNConfiguration::SetAllowSQLPrepare(const simba_wstring& allow_sqlprepare) {
  m_configuration[UL_ALLOW_SQLPREPARE] = allow_sqlprepare;
}
// Private
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::LoadLoggingProperties() {
  m_logger->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULDSNConfiguration", "LoadLoggingProperties");

  // Get the logging level, and ensure it fits one of the expected values.
  simba_wstring logLevel = GetDriverRegistryValue(SETTING_LOGLEVEL, "0");
  logLevel = NumberConverter::ConvertInt32ToWString(
      Simba::DSI::DSIFileLogger::ConvertStringToLogLevel(logLevel.GetAsUTF8()));

  m_configuration[SETTING_LOGLEVEL] = logLevel;
  m_configuration[SETTING_LOGPATH] = GetDriverRegistryValue(SETTING_LOGPATH, "");
  m_configuration[SETTING_LOGFILECOUNT] = GetDriverRegistryValue(
      SETTING_LOGFILECOUNT,
      NumberConverter::ConvertToString(DSI_FILELOGGER_DEFAULT_MAXFILECOUNT).c_str());

  simba_wstring size = GetDriverRegistryValue(
      SETTING_LOGFILESIZE,
      NumberConverter::ConvertToString(DSI_FILELOGGER_DEFAULT_MAXFILESIZE).c_str());
  try {
    // Convert from bytes to MB.
    simba_uint32 intSize = NumberConverter::ConvertWStringToUInt32(size);
    size = NumberConverter::ConvertToWString(intSize / BYTES_PER_MB);
  } catch (...) {
    // Use the default if something goes wrong.
    size = NumberConverter::ConvertToWString(DSI_FILELOGGER_DEFAULT_MAXFILESIZE /
                                             BYTES_PER_MB);
  }

  m_configuration[SETTING_LOGFILESIZE] = size;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULDSNConfiguration::ParseDSNAttribute(const simba_wstring& in_attributeString) {
  m_logger->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULDSNConfiguration", "ParseDSNAttribute");
  simba_string attributeStr = in_attributeString.GetAsUTF8();
  m_logger->LogInfo("OmniSci::ODBCDriver",
                    "ULDSNConfiguration",
                    "ParseDSNAttribute",
                    "%s",
                    attributeStr.c_str());
  if (!in_attributeString.IsEmpty()) {
    static const wstring pairDelimiter(L"\0", 1);
    static const wstring entryDelimiter = L"=";

    wstring attributeString = in_attributeString.GetAsPlatformWString();

    // Split the attribute string into key/value pairs, so each entry will have a single
    // key/value.
    simba_size_t beginPairSeparator = 0;
    simba_size_t endPairSeparator = attributeString.find(pairDelimiter);

    while (true) {
      wstring entry = attributeString.substr(beginPairSeparator, endPairSeparator);

      // Split this pair into a key and value.
      simba_size_t entrySeparator = entry.find(entryDelimiter);

      if (wstring::npos != entrySeparator) {
        wstring key = entry.substr(0, entrySeparator);

        if (key == DSN_CONFIG_KEY_DSN.GetAsPlatformWString()) {
          wstring dsn(entry.substr(entrySeparator + 1));
          SetDSN(dsn.c_str());
        } else {
          m_configuration[key] = simba_wstring(entry.substr(entrySeparator + 1));
        }
      }

      if (wstring::npos == endPairSeparator) {
        break;
      }

      // Advance to the next pair.
      beginPairSeparator = endPairSeparator + 1;
      endPairSeparator = attributeString.find(pairDelimiter, beginPairSeparator);
    }
  }
}
