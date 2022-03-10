// MapDInstaller.cpp : Defines the entry point for the console application.
//
#include <boost/filesystem.hpp>
#include <boost/system/error_code.hpp>
#include <sstream>

#include <Windows.h>
#include <atlstr.h>
#include <odbcinst.h>
#include <shlobj.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <array>
#include <iostream>
#include <vector>
#include "resource.h"

#define DRIVER32_IMAGE "HEAVYAIODBC32.dll"
#define MESSAGE_DIRECTORY "\\ErrorMessages\\en-US\\"
#define ERR_MESSAGE_DIR "C:\\Program Files\\HEAVY.AI\\ODBC\\ErrorMessages\\"
#define DRIVER_NAME "HEAVYAIODBCDriver"
#include <string>
using std::string;
std::string program_dir = getenv("ProgramFiles");
std::string default_install_dir = program_dir + std::string("\\HEAVY.AI\\ODBC");

BOOL IsElevated() {
  BOOL fRet = FALSE;
  HANDLE hToken = NULL;
  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken)) {
    TOKEN_ELEVATION Elevation;
    DWORD cbSize = sizeof(TOKEN_ELEVATION);
    if (GetTokenInformation(
            hToken, TokenElevation, &Elevation, sizeof(Elevation), &cbSize)) {
      fRet = Elevation.TokenIsElevated;
    }
  }
  if (hToken) {
    CloseHandle(hToken);
  }
  return fRet;
}
void DisplayError(HWND handle, DWORD err, char* auxMsg) {
  LPTSTR msg = NULL;

  FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                    FORMAT_MESSAGE_IGNORE_INSERTS,
                NULL,
                err,
                MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                (LPTSTR)&msg,
                0,
                NULL);
  MessageBox(
      handle,
      (auxMsg ? (std::string(msg) + std::string("\n") + std::string(auxMsg)).c_str()
              : msg),
      "Installer Error",
      MB_OK);
}

void InstallDriver(HWND hwndDlg, boost::filesystem::path& path) {
  char outPath[MAX_PATH];
  DWORD UsageCount, prevUsageCount;
  WORD retPathLen;
  BOOL ret;
  DWORD errCode;
  char errMsg[255];
  std::string pathStr = path.string();
  HKEY regHandle;
  int i;
  char sourcePath[MAX_PATH];

  char* manifest[12] = {"HEAVYAIODBC64.dll",
                        "libcrypto-1_1-x64.dll",
                        "libssl-1_1-x64.dll",
                        "sbicudt53_64.dll",
                        "sbicuin53_64.dll",
                        "sbicuuc53_64.dll",
                        DRIVER32_IMAGE,
                        "libcrypto-1_1.dll",
                        "libssl-1_1.dll",
                        "sbicudt53_32.dll",
                        "sbicuin53_32.dll",
                        "sbicuuc53_32.dll"};

  char* errMessage[8] = {"ErrorMessages\\en-US\\CBMessages.xml",
                         "ErrorMessages\\en-US\\CLIDSIMessages.xml",
                         "ErrorMessages\\en-US\\ClientMessages.xml",
                         "ErrorMessages\\en-US\\CSCommonMessages.xml",
                         "ErrorMessages\\en-US\\NetworkMessages.xml",
                         "ErrorMessages\\en-US\\ODBCMessages.xml",
                         "ErrorMessages\\en-US\\SQLEngineMessages.xml",
                         "ErrorMessages\\en-US\\MDMessages.xml"};

  typedef struct {
    char* key;
    char* value;
  } REG_ENTRIES;

  REG_ENTRIES driver_msg_value[6] = {"DriverManagerEncoding",
                                     "UTF-16",
                                     "DriverLocale",
                                     "en-US",
                                     "ErrorMessagesPath",
                                     ERR_MESSAGE_DIR,
                                     "LogLevel",
                                     "0",
                                     "LogNamespace",
                                     "",
                                     "LogPath",
                                     ""};
  boost::filesystem::path b32 = path;
  b32 /= DRIVER32_IMAGE;
  std::string b32_path = b32.string();
  REG_ENTRIES driver32_value[7] = {"Driver",
                                   (char*)(b32_path.c_str()),
                                   "Setup",
                                   (char*)(b32_path.c_str()),
                                   "APILevel",
                                   "1",
                                   "ConnectFunctions",
                                   "YYY",
                                   "Description",
                                   "32-bit MapD Driver",
                                   "DriverODBCVer",
                                   "03.80",
                                   "SQLLevel",
                                   "1"};

  if (!GetModuleFileName(NULL, sourcePath, MAX_PATH)) {
    DisplayError(hwndDlg, GetLastError(), sourcePath);
    return;
  }

  std::string::size_type loc = std::string(sourcePath).find("installer.exe", 0);

  sourcePath[loc] = '\0';
  char destPath[MAX_PATH];
  char sourceManifest[MAX_PATH];
  char pathCstr[MAX_PATH];

  if (pathStr.back() != '\\')
    pathStr.append("\\");
  strcpy(pathCstr, std::string(pathStr + "libs\\").c_str());
  for (i = 0; i < 12; i++) {
    sprintf(destPath, "%s%s", pathCstr, manifest[i]);
    sprintf(sourceManifest, "%s%s", sourcePath, manifest[i]);
    printf("Copying %s to %s\n", sourceManifest, destPath);
    if (!CopyFile(sourceManifest, destPath, FALSE)) {
      DisplayError(hwndDlg, GetLastError(), sourceManifest);
      return;
    }
  }

  for (i = 0; i < 8; i++) {
    std::string t = pathStr + "\\" + std::string(errMessage[i]);
    std::cout << ":" << pathStr << ":" << t << std::endl;
    if (!CopyFile((std::string(sourcePath) + std::string(errMessage[i])).c_str(),
                  t.c_str(),
                  FALSE)) {
      DisplayError(
          hwndDlg,
          GetLastError(),
          (char*)("Copying " + std::string(sourcePath) + std::string(errMessage[i]) +
                  " to " + std::string(MESSAGE_DIRECTORY) + std::string(errMessage[i]))
              .c_str());
      return;
    }
  }

  // Remove all previous versions of the driver, as this is a prerequisite to
  // installation.
  std::vector<std::string> previous_drivers{"HEAVYAIODBCDriver", "OmniSciDriver"};
  for (auto dname : previous_drivers) {
    prevUsageCount = UsageCount = 0;
    while (1) {
      ret = SQLRemoveDriver(dname.c_str(), FALSE, &UsageCount);
      if (!ret)
        break;
      else if (!UsageCount)
        break;
      else if (prevUsageCount == UsageCount) {
        MessageBox(hwndDlg,
                   "Failed to remove existing driver due to lack of administrator "
                   "privilege or corrupted registry.",
                   "Installation Failed",
                   MB_OK);
        return;
      }
      prevUsageCount = UsageCount;
    }
  }

  // Install the driver attributes in the registry.

  ret = SQLInstallDriverEx(
      "HEAVYAIODBCDriver\0Driver=HEAVYAIODBC64.DLL\0Description=HEAVY.AI ODBC "
      "Driver\0Setup=HEAVYAIODBC64.DLL\0APILevel=1\0ConnectFunctions="
      "YYY\0DriverODBCVer="
      "03."
      "80\0SQLLevel=1\0\0",
      pathCstr,
      outPath,
      MAX_PATH,
      &retPathLen,
      ODBC_INSTALL_COMPLETE,
      &UsageCount);
  if (!ret) {
    if (SQLInstallerError(1, &errCode, errMsg, 255, NULL) == SQL_SUCCESS)
      MessageBox(hwndDlg, errMsg, "Installer Error", MB_OK);
    else
      MessageBox(hwndDlg,
                 "Installation failed due to unknown error.",
                 "Installation Failed",
                 MB_OK);
    return;
  }

  // Add configuration attributes that Simba looks for in the registry.  The key
  // attribute
  // is the error message path.

  errCode = RegCreateKeyEx(HKEY_LOCAL_MACHINE,
                           "Software\\HEAVY.AI\\ODBC\\Driver",
                           0,
                           NULL,
                           REG_OPTION_NON_VOLATILE,
                           KEY_WRITE,
                           NULL,
                           &regHandle,
                           NULL);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(hwndDlg, errCode, "Software\\HEAVY.AI\\ODBC\\Driver");
    return;
  }

  for (i = 0; i < 6; i++) {
    errCode = RegSetValueEx(regHandle,
                            driver_msg_value[i].key,
                            0,
                            REG_SZ,
                            (const BYTE*)driver_msg_value[i].value,
                            (DWORD)strlen(driver_msg_value[i].value) + 1);
    if (errCode != ERROR_SUCCESS) {
      DisplayError(hwndDlg, errCode, driver_msg_value[i].key);
      return;
    }
  }

  errCode = RegCloseKey(regHandle);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(hwndDlg, errCode, "Close key");
    return;
  }

  errCode = RegCreateKeyEx(HKEY_LOCAL_MACHINE,
                           "SOFTWARE\\Wow6432Node\\ODBC\\ODBCINST.INI\\HEAVYAIODBCDriver",
                           0,
                           NULL,
                           REG_OPTION_NON_VOLATILE,
                           KEY_WRITE,
                           NULL,
                           &regHandle,
                           NULL);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(
        hwndDlg, errCode, "SOFTWARE\\Wow6432Node\\ODBC\\ODBCINST.INI\\HEAVYAIODBCDriver");
    return;
  }

  for (i = 0; i < 2; i++) {
    if (destPath[strlen(outPath) - 1] == '\\')
      strcpy(destPath,
             (char*)(std::string(outPath) + std::string(DRIVER32_IMAGE)).c_str());
    else
      strcpy(
          destPath,
          (char*)(std::string(outPath) + std::string("\\") + std::string(DRIVER32_IMAGE))
              .c_str());
    errCode = RegSetValueEx(regHandle,
                            driver32_value[i].key,
                            0,
                            REG_SZ,
                            (const BYTE*)destPath,
                            (DWORD)strlen(destPath) + 1);
    if (errCode != ERROR_SUCCESS) {
      DisplayError(hwndDlg, errCode, outPath);
      return;
    }
  }

  for (i = 2; i < 7; i++) {
    errCode = RegSetValueEx(regHandle,
                            driver32_value[i].key,
                            0,
                            REG_SZ,
                            (const BYTE*)driver32_value[i].value,
                            (DWORD)strlen(driver32_value[i].value) + 1);
    if (errCode != ERROR_SUCCESS) {
      DisplayError(hwndDlg, errCode, outPath);
      return;
    }
  }

  errCode = RegCloseKey(regHandle);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(hwndDlg, errCode, "Close key");
    return;
  }

  errCode = RegOpenKeyEx(HKEY_LOCAL_MACHINE,
                         "SOFTWARE\\Wow6432Node\\ODBC\\ODBCINST.INI\\ODBC Drivers",
                         0,
                         KEY_WRITE,
                         &regHandle);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(
        hwndDlg, errCode, "SOFTWARE\\Wow6432Node\\ODBC\\ODBCINST.INI\\ODBC Drivers");
    return;
  }

  errCode = RegSetValueEx(regHandle,
                          DRIVER_NAME,
                          0,
                          REG_SZ,
                          (const BYTE*)"Installed",
                          (DWORD)strlen("Installed") + 1);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(hwndDlg, errCode, DRIVER_NAME);
    return;
  }

  errCode = RegCloseKey(regHandle);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(hwndDlg, errCode, "Close key");
    return;
  }

  errCode = RegCreateKeyEx(HKEY_LOCAL_MACHINE,
                           "Software\\Wow6432Node\\HEAVY.AI\\ODBC\\Driver",
                           0,
                           NULL,
                           REG_OPTION_NON_VOLATILE,
                           KEY_WRITE,
                           NULL,
                           &regHandle,
                           NULL);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(
        hwndDlg, errCode, "SOFTWARE\\Wow6432Node\\ODBC\\ODBCINST.INI\\ODBC Drivers");
    return;
  }
  for (i = 0; i < 6; i++) {
    errCode = RegSetValueEx(regHandle,
                            driver_msg_value[i].key,
                            0,
                            REG_SZ,
                            (const BYTE*)driver_msg_value[i].value,
                            (DWORD)strlen(driver_msg_value[i].value) + 1);
    if (errCode != ERROR_SUCCESS) {
      DisplayError(hwndDlg, errCode, driver_msg_value[i].key);
      return;
    }
  }

  errCode = RegCloseKey(regHandle);
  if (errCode != ERROR_SUCCESS) {
    DisplayError(hwndDlg, errCode, "Close key");
    return;
  }

  // The sbi DLL's require Visual C runtime libraries.  If the target machine
  // does not
  // have Visual Studio installed, install the libraries from the Microsoft
  // Redistribution
  // Kit.
  std::string system_base_path(MAX_PATH, '\0');
  if (!GetEnvironmentVariable(
          "systemroot", &system_base_path[0], system_base_path.length())) {
    system_base_path = "C:\\Windows";
  } else {
    system_base_path.resize(strlen(system_base_path.c_str()));
  }

  // Note windows OS keeps x64 libs in system32 and x86(32 bit) in syswow64
  std::string vc_runtime1 = system_base_path + "\\system32\\vcruntime140_1.dll";
  std::string vc_runtime = system_base_path + "\\system32\\vcruntime140.dll";
  ret = IDCANCEL;
  if (!PathFileExists(vc_runtime.c_str()) || !PathFileExists(vc_runtime1.c_str())) {
    ret = MessageBox(hwndDlg,
                     "Microsoft components required to run the ODBC driver are missing.  "
                     "Installing the "
                     "Microsoft Visual C++ 2019 Redistributable (x64)",
                     "Runtime Library Installation Required",
                     MB_OKCANCEL);
  }

  std::string dq = "\"";
  if (ret != IDCANCEL) {
    system((dq + std::string(sourcePath) + std::string("vcredist_x64.exe") + dq).c_str());
  }

  // reset vc_runtime to 32 bit version
  vc_runtime = system_base_path + "\\syswow64\\vcruntime140.dll";

  if (!PathFileExists(vc_runtime.c_str())) {
    ret = MessageBox(hwndDlg,
                     "Microsoft components required to run the ODBC driver are missing.  "
                     "Installing the "
                     "Microsoft Visual C++ 2019 Redistributable (x86)",
                     "Runtime Library Installation Required",
                     MB_OKCANCEL);
  }

  if (ret != IDCANCEL) {
    system((dq + std::string(sourcePath) + std::string("vcredist_x86.exe") + dq).c_str());
  }

  MessageBox(hwndDlg, "SUCCESS!", "Installation Succeeded", MB_OK);
}

INT_PTR CALLBACK InstProc(HWND hwndDlg, UINT message, WPARAM wParam, LPARAM lParam) {
  BOOL fError = FALSE;
  BOOL retValue = TRUE;
  BROWSEINFO info = {0};

  char path[MAX_PATH];
  std::array<char, MAX_PATH> input_path;
  DWORD errCode;

  switch (message) {
    case WM_INITDIALOG: {
      SetDlgItemText(hwndDlg, IDC_EDIT1, default_install_dir.c_str());
      return TRUE;
    }
    case WM_COMMAND: {
      switch (LOWORD(wParam)) {
        case IDC_BUTTON1: {
          LPITEMIDLIST pidl = SHBrowseForFolder(&info);

          if (NULL != pidl) {
            // Get the name of the folder.
            if (SHGetPathFromIDList(pidl, path)) {
              SetDlgItemText(hwndDlg, IDC_EDIT1, path);
            }
            // Free memory used.
            IMalloc* imalloc = 0;
            if (SUCCEEDED(SHGetMalloc(&imalloc))) {
              imalloc->Free(pidl);
              imalloc->Release();
            }
          }
          break;
        }

        case IDOK: {
          if (!IsElevated()) {
            MessageBox(
                hwndDlg, "You must run with admin privileges.", "Installer Error", MB_OK);
            return TRUE;
          }
          GetDlgItemText(hwndDlg, IDC_EDIT1, &(input_path[0]), MAX_PATH);
          auto std_end = std::find(input_path.begin(), input_path.end(), '\0');
          // make sure the string started and ended
          if (std_end == input_path.end() || std_end == input_path.begin()) {
            MessageBox(hwndDlg,
                       "You must spefcify a valid installation path.",
                       "Installer Error",
                       MB_OK);
            return TRUE;
          }

          boost::filesystem::path base_path(input_path.begin(), std_end);

          if (!boost::filesystem::is_directory(base_path)) {
            std::string err = std::string("The path ") + std::string("path") +
                              std::string(" does not exist. Create it?");
            const int rc =
                MessageBox(hwndDlg, err.c_str(), "Installer Warning", MB_OKCANCEL);
            if (rc == IDCANCEL)
              return TRUE;
          }

          boost::system::error_code ec;

          if (!boost::filesystem::create_directories(base_path, ec) &&
              ec.value() != boost::system::errc::success) {
            std::stringstream sstr;

            sstr << "Error [" << ec.message() << "]. Creating [" << base_path << "]";
            DisplayError(hwndDlg, GetLastError(), const_cast<char*>(sstr.str().c_str()));
            return TRUE;
          }
          boost::filesystem::path lib_dir = base_path;
          lib_dir /= boost::filesystem::path("libs");
          if (!boost::filesystem::create_directories(lib_dir, ec) &&
              ec.value() != boost::system::errc::success) {
            std::stringstream sstr;

            sstr << "Error [" << ec.message() << "]. Creating [" << lib_dir << "]";
            DisplayError(hwndDlg, GetLastError(), const_cast<char*>(sstr.str().c_str()));
            return TRUE;
          }
          boost::filesystem::path err_msg_dir = base_path;
          err_msg_dir /= boost::filesystem::path("ErrorMessages");
          if (!boost::filesystem::create_directories(err_msg_dir, ec) &&
              ec.value() != boost::system::errc::success) {
            std::stringstream sstr;

            sstr << "Error [" << ec.message() << "]. Creating [" << err_msg_dir << "]";
            DisplayError(hwndDlg, GetLastError(), const_cast<char*>(sstr.str().c_str()));
            return TRUE;
          }
          boost::filesystem::path err_msg_language_dir = err_msg_dir;
          err_msg_language_dir /= "en-US";
          if (!boost::filesystem::create_directories(err_msg_language_dir) &&
              ec.value() != boost::system::errc::success) {
            std::stringstream sstr;
            sstr << "Error [" << ec.message() << "]. Creating [" << err_msg_language_dir
                 << "]";
            DisplayError(hwndDlg, GetLastError(), const_cast<char*>(sstr.str().c_str()));
            return TRUE;
          }

          InstallDriver(hwndDlg, base_path);
          EndDialog(hwndDlg, FALSE);
          break;
        }
        case IDCANCEL: {
          EndDialog(hwndDlg, FALSE);
          break;
        }
        default: {
          // Unknown command.
          retValue = FALSE;
          break;
          break;
        }
      }
    }
    case WM_DESTROY:
    case WM_NCDESTROY: {
      // WM_DESTROY - Destroy the dialog box. No action needs to be taken.
      // WM_NCDESTROY - Sent after the dialog box has been destroyed.  No action
      // needs to
      // be taken.
      break;
    }
    default: {
      // Unknown command.
      retValue = FALSE;
      break;
    }
  }
  return retValue;
}

int main() {
  DialogBoxParam(GetModuleHandle(0), MAKEINTRESOURCE(IDD_DIALOG1), NULL, &InstProc, NULL);

  return 0;
}
