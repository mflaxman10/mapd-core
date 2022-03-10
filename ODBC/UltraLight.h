// =================================================================================================
///  @file UltraLight.h
///
///  UltraLight constants
///
///  Copyright (C) 2005-2014 Simba Technologies Incorporated.
// =================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULTRALIGHT_H_
#define _SIMBA_ULTRALIGHT_ULTRALIGHT_H_

#include "ILogger.h"
#include "Simba.h"
#include "odbcversion.h"

#include <boost/filesystem.hpp>
#include "DiagState.h"
#include "ErrorException.h"
#include "PersistentClient.h"
#include "boost/shared_ptr.hpp"
namespace Simba {
namespace UltraLight {
/// Driver Version.  Also updated in UltraLightVersion.rc.

/// Component identifier for UltraLight errors.
static const simba_int32 UL_ERROR = 101;

// The error messages file to use.
#define ERROR_MESSAGES_FILE "MDMessages"

// The Windows branding for the driver.
#define DRIVER_WINDOWS_BRANDING "HEAVY.AI\\ODBC"

/*
 * These three macros are used by the Simba
 * libraries to find the simba ultralight ini file
 * which contains the [Driver] config section,
 * which inturn provides the link to the required
 * ODBCInstLib
 *
 * I've (Jack) experimented with making the value to
 * odbcinst.ini and adding the [Driver] section to that
 * file.  This worked and reduced the number of required
 * config files.  [TODO investigate any issues in
 * making this change]
 */

// The Linux branding for the driver.
#define DRIVER_LINUX_BRANDING "simba.ultralight.ini"

// The IOS branding for the driver.
#define DRIVER_IOS_BRANDING "simba.ultralight.plist"

// The Linux branding for the server.
#define SERVER_LINUX_BRANDING "simbaserver.ultralight.ini"

// The driver vendor name.
#define DRIVER_VENDOR "HEAVY.AI"

// Maximum length of a TEXT column 32767 == 0x7fff
#define MAX_VARCHAR_LEN 0x7fff

/// The connection key to use when looking up the DSN in the connection string.
static const simba_wstring UL_DSN_KEY(L"DSN");

/// SERVER (host) machine.
static const simba_wstring UL_SERVER_KEY(L"SERVER");

/// HOST (alternate to SERVER)
static const simba_wstring UL_HOST_KEY(L"HOST");

/// Port may be listed separately from host or server
static const simba_wstring UL_PORT_KEY(L"PORT");

/// The connection key to use when looking up the UID in the connection string.
static const simba_wstring UL_UID_KEY(L"UID");

/// The connection key to use when looking up the PWD in the connection string.
static const simba_wstring UL_PWD_KEY(L"PWD");

/// The connection key to use when looking up the LNG in the connection string.
static const simba_wstring UL_DATABASE_KEY(L"DATABASE");

/// The connection key to use for setting maximum fetched rows in the connection string.
static const simba_wstring UL_MAX_ROWS_KEY(L"MAX_ROWS");
static const simba_wstring UL_CONNECTION_TIMEOUT_KEY(L"CONNECTION_TIMEOUT");
static const simba_wstring UL_ALLOW_ANONYMOUS_SERVER(L"ALLOW_ANONYMOUS_SERVER");
static const simba_wstring UL_PROTOCOL_KEY(L"PROTOCOL");
static const simba_wstring UL_SERVER_CA_CERT_KEY(L"SERVER_CA_CERT");
static const simba_wstring UL_ALLOW_QUOTE_TEXT_ESCAPE(L"QUOTE_TEXT_ESCAPE");
static const simba_wstring UL_ALLOW_LF_TEXT_ESCAPE(L"LF_TEXT_ESCAPE");
static const simba_wstring UL_REMOVE_SCHEMA_PLACEHOLDER(L"REMOVE_SCHEMA_PLACEHOLDER");
static const simba_wstring UL_ALLOW_SQLPREPARE(L"ALLOW_SQLPREPARE");
/// The connection key to use when looking up the LNG in the connection string.
// static const simba_wstring UL_LNG_KEY(L"LNG");

/// The faked catalog for the hardcoded data.
static const simba_wstring UL_CATALOG(L"FakeCatalog");

/// The faked schema for the hardcoded data.
static const simba_wstring UL_SCHEMA(L"FakeSchema");

/// The faked table for the hardcoded data.
static const simba_wstring UL_TABLE(L"Person");
}  // namespace UltraLight
}  // namespace Simba

inline std::wstring w_converter(std::string input) {
  return std::wstring(input.begin(), input.end());
}
inline std::pair<std::string, std::string> file_path_split(
    const std::string& full_path_name) {
  boost::filesystem::path pathObj(full_path_name);
  return std::pair<std::string, std::string>(pathObj.filename().string(),
                                             pathObj.parent_path().string());
}

////////////////////////////////////////////////////////////////////////////////////////////////////
/// MACRO Definitions
///
/// Macros to facilitate exception throwing in the UltraLight DSII.
////////////////////////////////////////////////////////////////////////////////////////////////////
constexpr const char* logged_namespace = "HEAVY.AI::ODBCDriver";
#define LOCAL_ENTER(logger)                                                              \
  if (LOG_TRACE <= (logger)->GetLogLevel()) {                                            \
    std::string ref(std::string(__func__) + ":" + std::to_string(__LINE__));             \
    ENTRANCE_LOG(                                                                        \
        logger, logged_namespace, file_path_split(__FILE__).first.c_str(), ref.c_str()); \
  }
// Throw an ErrorException with state key DIAG_GENERAL_ERROR, component id UL_ERROR, and
// the given message id.  Row number and column number may also be specified.
#define ULTHROWGEN(...)                                             \
  {                                                                 \
    throw Simba::Support::ErrorException(                           \
        Simba::Support::DIAG_GENERAL_ERROR, UL_ERROR, __VA_ARGS__); \
  }

// Throw an ErrorException with state key DIAG_GENERAL_ERROR, component id UL_ERROR, and
// the given message id.
#define ULTHROWGEN1(id, param)                                        \
  {                                                                   \
    std::vector<simba_wstring> msgParams;                             \
    msgParams.push_back(param);                                       \
    throw Simba::Support::ErrorException(                             \
        Simba::Support::DIAG_GENERAL_ERROR, UL_ERROR, id, msgParams); \
  }

// Throw an ErrorException with the given state key and component id UL_ERROR, with the
// given message id.
#define ULTHROW(key, id) \
  { throw Simba::Support::ErrorException(key, UL_ERROR, id); }

/*
 * ULThrow 1 and ULThrow 2 will also contain __FILE__ and __LINE__.
 */

// Throw an ErrorException with the given state key, component id UL_ERROR, the given
// message id and the given message parameter.
#define ULTHROW1(key, id, param)                                         \
  {                                                                      \
    std::vector<simba_wstring> msgParams;                                \
    msgParams.push_back(simba_wstring(file_path_split(__FILE__).first)); \
    msgParams.push_back(simba_wstring(std::to_string(__LINE__)));        \
    msgParams.push_back(param);                                          \
    throw Simba::Support::ErrorException(key, UL_ERROR, id, msgParams);  \
  }

// Throw an ErrorException with the given state key, component id UL_ERROR, the given
// message id and the two given message parameters.
#define ULTHROW2(key, id, param1, param2)                                \
  {                                                                      \
    std::vector<simba_wstring> msgParams;                                \
    msgParams.push_back(simba_wstring(file_path_split(__FILE__).first)); \
    msgParams.push_back(simba_wstring(std::to_string(__LINE__)));        \
    msgParams.push_back(param1);                                         \
    msgParams.push_back(param2);                                         \
    throw Simba::Support::ErrorException(key, UL_ERROR, id, msgParams);  \
  }

// Key must point to an xml error message taking 3 extra argumnets
// on original message
#define EXTRA_EXCEPTION_DETAILS(key, id, ex, msg) \
  extra_exception_details(__FILE__, __LINE__, key, id, ex, msg)
inline void extra_exception_details(std::string file,
                                    unsigned int lineno,
                                    DiagState key,
                                    simba_wstring id,
                                    Simba::Support::ErrorException& ex,
                                    simba_wstring& message) {
  const std::vector<simba_wstring>* old_msg_params = ex.GetMessageParams();
  {
    std::vector<simba_wstring> msg_params;
    msg_params = *old_msg_params;
    msg_params.push_back(simba_wstring(file_path_split(file).first));
    msg_params.push_back(simba_wstring(std::to_string(lineno)));
    msg_params.push_back(message);
    throw Simba::Support::ErrorException(
        key, Simba::UltraLight::UL_ERROR, id, msg_params);
  }
}

#endif
