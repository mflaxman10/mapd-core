//==================================================================================================
///  @file ULMainDialog.cpp
///
///  Implementation of the class ULMainDialog.
///
///  Copyright (C) 2014 Simba Technologies Incorporated.
//==================================================================================================

#include "ULMainDialog.h"

#include "NumberConverter.h"
// Windows and Simba define these macros
#ifdef VER_PRODUCTVERSION
#undef VER_PRODUCTVERSION
#endif
#ifdef VER_PRODUCTVERSION_STR
#undef VER_PRODUCTVERSION_STR
#endif
#ifdef VER_COMPANYNAME_STR
#undef VER_COMPANYNAME_STR
#endif
#ifdef VER_LEGALTRADEMARKS_STR
#undef VER_LEGALTRADEMARKS_STR
#endif
#include "ProductVersion.h"
#include "ULConnection.h"
#include "ULDialogConsts.h"
#include "ULLoggingDialog.h"
#include "ULResourceHelper.h"
#include "ULSetupException.h"
#include "resource.h"

#include <iostream>
#include <vector>
#undef BOOST_HAS_PRAGMA_DETECT_MISMATCH
#include <boost/algorithm/string.hpp>

#include <shobjidl.h>
#include <windows.h>
using namespace Simba::UltraLight;
using namespace std;

void ULMainDialog::dir_browser(HWND in_dialogHandle) {
  std::wstring result = L"";
  HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  if (SUCCEEDED(hr)) {
    IFileOpenDialog* pFileOpen;

    // Create the FileOpenDialog object.
    hr = CoCreateInstance(CLSID_FileOpenDialog,
                          NULL,
                          CLSCTX_ALL,
                          IID_IFileOpenDialog,
                          reinterpret_cast<void**>(&pFileOpen));

    if (SUCCEEDED(hr)) {
      // Show the Open dialog box.
      hr = pFileOpen->Show(in_dialogHandle);

      // Get the file name from the dialog box.
      if (SUCCEEDED(hr)) {
        IShellItem* pItem;
        hr = pFileOpen->GetResult(&pItem);
        if (SUCCEEDED(hr)) {
          PWSTR pszFilePath;
          hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);

          // Display the file name to the user.
          if (SUCCEEDED(hr)) {
            result = pszFilePath;

            CoTaskMemFree(pszFilePath);
          }
          pItem->Release();
        }
      }
      pFileOpen->Release();
    }
    CoUninitialize();
  }
  SetEditText(in_dialogHandle, IDC_PATH_TO_CA, result);
  return;
}
// Public
// ==========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
bool ULMainDialog::Show(HWND in_parentWindow,
                        ULDSNConfiguration& in_configSettings,
                        bool in_onlyRequired /* = false */) {
  in_configSettings.GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "Show");

  DialogSettings settings(in_configSettings, in_onlyRequired);

  // Use the windows functions to show a dialog box which returns true if the user OK'ed
  // it, false otherwise.

  // Show the dialog box and get if the user pressed OK or cancel.
  // MAINTENANCE NOTE: "false !=" is added to avoid compiler warning:
  // warning C4800: 'INT_PTR' : forcing value to bool 'true' or 'false' (performance
  // warning)
  return (false != DialogBoxParam(ULResourceHelper::GetModuleInstance(),
                                  MAKEINTRESOURCE(IDD_DIALOG_DSN_CONFIG),
                                  in_parentWindow,
                                  reinterpret_cast<DLGPROC>(ActionProc),
                                  reinterpret_cast<LPARAM>(&settings)));
}

// Private
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
INT_PTR ULMainDialog::ActionProc(HWND hwndDlg,
                                 UINT message,
                                 WPARAM wParam,
                                 LPARAM lParam) {
  INT_PTR returnValue = static_cast<INT_PTR>(true);

  try {
    // Switch through the different messages that can be sent to the dialog by Windows and
    // take the appropriate action.
    switch (message) {
      case WM_INITDIALOG: {
        Initialize(hwndDlg, lParam);
        break;
      }

      case WM_COMMAND: {
        // The user has done some action on the dialog box.
        switch (LOWORD(wParam)) {
          case IDOK: {
            // OK button pressed.
            DoOkAction(hwndDlg);
            break;
          }
          case IDC_RADIO_BINARY:
          case IDC_RADIO_HTTP: {
            HWND hndl = GetDlgItem(hwndDlg, IDC_CHECK_ANONYMOUS_SERVER);
            CheckDlgButton(hwndDlg, IDC_CHECK_ANONYMOUS_SERVER, BST_UNCHECKED);
            EnableWindow(hndl, FALSE);
            break;
          }
          case IDC_RADIO_BINARY_ENC:
          case IDC_RADIO_HTTPS: {
            HWND hndl = GetDlgItem(hwndDlg, IDC_CHECK_ANONYMOUS_SERVER);

            EnableWindow(hndl, TRUE);
            break;
          }
          case IDCANCEL: {
            // Cancel button pressed.
            DoCancelAction(hwndDlg);
            break;
          }

          case IDC_BUTTON_LOGGING: {
            DoLoggingDialogAction(hwndDlg);
            break;
          }

          case IDC_BUTTON_TEST: {
            DoTestAction(hwndDlg);
            break;
          }
          case IDC_BUTTON_BROWSE: {
            dir_browser(hwndDlg);
          }
          case IDC_PATH_TO_CA:
          case IDC_EDIT_DSN:
          case IDC_EDIT_HOST:
          case IDC_EDIT_PWD:
          case IDC_EDIT_USER:
          case IDC_EDIT_DATABASE: {
            // Only changes to required fields will be checked for disabling/enabling of
            // OK button.
            if (EN_CHANGE == HIWORD(wParam)) {
              // Enable/Disable the OK button if required fields are filled/empty.
              CheckEnableButtons(hwndDlg);
            }

            break;
          }

          default: {
            // Unknown command.
            returnValue = static_cast<INT_PTR>(false);
            break;
          }
        }
        break;
      }

      case WM_DESTROY:
      case WM_NCDESTROY: {
        // WM_DESTROY - Destroy the dialog box. No action needs to be taken.
        // WM_NCDESTROY - Sent after the dialog box has been destroyed.  No action needs
        // to be taken.
        break;
      }

      default: {
        // Unrecognized message.
        returnValue = static_cast<INT_PTR>(false);
        break;
      }
    }
  } catch (ULSetupException& e) {
    const simba_wstring wErrMsg = e.GetErrorMsg();
    const simba_string errMsg = wErrMsg.GetAsUTF8();

    ULDSNConfiguration* config = GET_CONFIG(hwndDlg, ULDSNConfiguration);
    assert(config);
    config->GetLog()->LogError(
        "OmniSci::ODBCDriver", "ULMainDialog", "ActionProc", "%s", errMsg.c_str());
    ShowErrorDialog(hwndDlg, wErrMsg);
  } catch (ErrorException& e) {
    ULDSNConfiguration* config = GET_CONFIG(hwndDlg, ULDSNConfiguration);
    assert(config);
    config->GetLog()->LogError("OmniSci::ODBCDriver", "ULMainDialog", "ActionProc", e);
    ShowErrorDialog(hwndDlg, e);
  }

  return returnValue;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::CheckEnableButtons(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  bool enableOK = !IsEditEmpty(in_dialogHandle, IDC_EDIT_USER);

  if (enableOK && (CT_CONNECTION != config->GetConfigType())) {
    // We don't care about the DSN if only doing a connection dialog.
    enableOK = !IsEditEmpty(in_dialogHandle, IDC_EDIT_DSN);
  }

  bool enableTest = enableOK && !IsEditEmpty(in_dialogHandle, IDC_EDIT_PWD);

  // If any required fields are empty, then disable the OK and test button.
  EnableWindow(GetDlgItem(in_dialogHandle, IDOK), enableOK);
  EnableWindow(GetDlgItem(in_dialogHandle, IDC_BUTTON_TEST), enableTest);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::DoCancelAction(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "DoCancelAction");

  EndDialog(in_dialogHandle, false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::DoLoggingDialogAction(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "DoLoggingDialogAction");

  ULLoggingDialog loggingDialog;
  loggingDialog.Show(in_dialogHandle, *config);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::DoOkAction(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "DoOkAction");

  try {
    //       SaveSettings(in_dialogHandle, (CT_CONNECTION == config->GetConfigType()));
    SaveSettings(in_dialogHandle, true);
    EndDialog(in_dialogHandle, true);
  } catch (ULSetupException& e) {
    const simba_wstring wErrMsg = e.GetErrorMsg();
    const simba_string errMsg = wErrMsg.GetAsUTF8();

    config->GetLog()->LogError(
        "OmniSci::ODBCDriver", "ULMainDialog", "DoOkAction", errMsg.c_str());
    ShowErrorDialog(in_dialogHandle, wErrMsg);
  } catch (ErrorException& e) {
    config->GetLog()->LogError("OmniSci::ODBCDriver", "ULMainDialog", "DoOkAction", e);
    ShowErrorDialog(in_dialogHandle, e);
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::DoTestAction(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "DoTestAction");

  try {
    SaveSettings(in_dialogHandle, true);

    ULTestResultDialog testDialog;
    testDialog.Show(in_dialogHandle, *config);
  } catch (ErrorException& e) {
    config->GetLog()->LogError("OmniSci::ODBCDriver", "ULMainDialog", "DoTestAction", e);
    ShowErrorDialog(in_dialogHandle, e);
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::Initialize(HWND in_dialogHandle, LPARAM in_lParam) {
  // Store handle to connect information.
  DialogSettings* dialogSettings = reinterpret_cast<DialogSettings*>(in_lParam);
  assert(dialogSettings);

  ULDSNConfiguration* settings = &dialogSettings->m_configSettings;
  SetProp(in_dialogHandle, CONF_PROP, reinterpret_cast<HANDLE>(settings));

  settings->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "Initialize");

  ULBaseDialog::CenterDialog(in_dialogHandle);
  ULBaseDialog::SetIcon(in_dialogHandle, IDI_ICON1);
  InitializeText(in_dialogHandle, (CT_CONNECTION == settings->GetConfigType()));

  // Restrict the length of the DSN edit box.
  SendDlgItemMessage(
      in_dialogHandle, IDC_EDIT_DSN, EM_SETLIMITTEXT, ULDialogConsts::MaxDsnLength, 0);

  // Restrict the length of the description edit box.
  SendDlgItemMessage(
      in_dialogHandle, IDC_EDIT_DESC, EM_SETLIMITTEXT, ULDialogConsts::MaxDescLength, 0);

  // Set the text boxes.
  SetEditText(in_dialogHandle, IDC_EDIT_DSN, settings->GetDSN());
  SetEditText(in_dialogHandle, IDC_EDIT_DESC, settings->GetDescription());
  SetEditText(in_dialogHandle, IDC_EDIT_PWD, settings->GetPassword());
  if (settings->GetServer().GetLength() > 0 && settings->GetPort().GetLength() > 0)
    SetEditText(in_dialogHandle,
                IDC_EDIT_HOST,
                settings->GetServer() + L":" + settings->GetPort());
  else
    SetEditText(in_dialogHandle, IDC_EDIT_HOST, settings->GetServer());
  SetEditText(in_dialogHandle, IDC_EDIT_USER, settings->GetUser());
  SetEditText(in_dialogHandle, IDC_EDIT_DATABASE, settings->GetDatabase());
  simba_wstring maxRows = settings->GetMaxRows();
  if (!maxRows.GetLength())
    maxRows = L"10000";
  SetEditText(in_dialogHandle, IDC_EDIT_MAX_ROWS, maxRows);
  simba_wstring connectionTimeout = settings->GetConnectionTimeout();
  SetEditText(in_dialogHandle, IDC_EDIT_CONNECTION_TIMEOUT, connectionTimeout);

  SetEditText(in_dialogHandle, IDC_PATH_TO_CA, settings->GetCACertPath());
  simba_wstring protocol = settings->GetProtocol();

  if (settings->GetAllowAnonymousServer() == L"true") {
    CheckDlgButton(in_dialogHandle, IDC_CHECK_ANONYMOUS_SERVER, BST_CHECKED);
  } else {
    CheckDlgButton(in_dialogHandle, IDC_CHECK_ANONYMOUS_SERVER, BST_UNCHECKED);
  }

  CheckDlgButton(
      in_dialogHandle,
      IDC_CHECK_ESCAPE_CHAR,
      (settings->GetAllowTextEscape() == L"true") ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(
      in_dialogHandle,
      IDC_CHECK_USE_SCHEMA_PLACEHOLDER,
      (settings->GetUseSchemaPlaceHolder() == L"true") ? BST_CHECKED : BST_UNCHECKED);

  HWND hndl = GetDlgItem(in_dialogHandle, IDC_CHECK_ANONYMOUS_SERVER);
  EnableWindow(hndl, FALSE);
  if (protocol.ToLower() == L"http") {
    CheckRadioButton(in_dialogHandle, IDC_RADIO_BINARY, IDC_RADIO_HTTP, IDC_RADIO_HTTP);
  } else if (protocol.ToLower() == L"https") {
    CheckRadioButton(in_dialogHandle, IDC_RADIO_BINARY, IDC_RADIO_HTTPS, IDC_RADIO_HTTPS);
    EnableWindow(hndl, TRUE);
  } else if (protocol.ToLower() == L"binary_ssl") {
    CheckRadioButton(
        in_dialogHandle, IDC_RADIO_BINARY, IDC_RADIO_BINARY_ENC, IDC_RADIO_BINARY_ENC);
    EnableWindow(hndl, TRUE);
  } else {
    CheckRadioButton(
        in_dialogHandle, IDC_RADIO_BINARY, IDC_RADIO_BINARY, IDC_RADIO_BINARY);
  }

  SetEditText(in_dialogHandle, IDC_PATH_TO_CA, settings->GetCACertPath());
  if (CT_EXISTING_DSN == settings->GetConfigType()) {
    settings->GetLog()->LogTrace(
        "OmniSci::ODBCDriver", "ULMainDialog", "Initialize", "Modifying existing DSN.");

    // Disable editing the DSN name when not creating a new DSN.
    EnableWindow(GetDlgItem(in_dialogHandle, IDC_EDIT_DSN), FALSE);
  } else if (CT_NEW_DSN == settings->GetConfigType()) {
    settings->GetLog()->LogTrace(
        "OmniSci::ODBCDriver", "ULMainDialog", "Initialize", "Creating a new DSN.");
  } else {
    settings->GetLog()->LogTrace("OmniSci::ODBCDriver",
                                 "ULMainDialog",
                                 "Initialize",
                                 "Showing a connection dialog.");

    // Hide some of the configuration settings and disable others if this is a connection
    // dialog.
    EnableWindow(GetDlgItem(in_dialogHandle, IDC_EDIT_DSN), FALSE);
    EnableWindow(GetDlgItem(in_dialogHandle, IDC_EDIT_DESC), FALSE);
    ShowWindow(GetDlgItem(in_dialogHandle, IDC_BUTTON_TEST), SW_HIDE);
    ShowWindow(GetDlgItem(in_dialogHandle, IDC_BUTTON_LOGGING), SW_HIDE);

    // Set the password in the dialog since it may have been specified.
    SetEditText(in_dialogHandle, IDC_EDIT_PWD, settings->GetPassword());
  }

  // Check to make sure that the required fields are filled.
  CheckEnableButtons(in_dialogHandle);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::InitializeText(HWND in_dialogHandle, bool in_isConnDialog) {
  CString string;
  SQLWCHAR driver[MAX_PATH];
  DWORD cbData;
  DWORD type;
  CString version("v");

  if (in_isConnDialog) {
    ULResourceHelper::LoadStringResource(IDS_CONN_MAIN_TITLE, string);
  } else {
    ULResourceHelper::LoadStringResource(IDS_MAIN_TITLE, string);
  }
  SetWindowText(in_dialogHandle, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_DSN, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_DSN, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_DESC, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_DESC, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_HOST, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_HOST, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_USER, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_USER, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_PWD, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_PWD, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_DATABASE, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_DATABASE, string);

  ULResourceHelper::LoadStringResource(IDS_STATIC_MAX_ROWS, string);
  SetDlgItemText(in_dialogHandle, IDC_STATIC_MAX_ROWS, string);

  // if(IsDlgButtonChecked(in_dalogHandle, IDC_ENCRYPT_DATA))

  version += VER_PRODUCTVERSION_STR;

#ifdef PLATFORM_IS_64_BIT
  ULResourceHelper::LoadStringResource(IDS_STATIC_VERSION_64, string);
#else
  ULResourceHelper::LoadStringResource(IDS_STATIC_VERSION_32, string);
#endif
  version += string;
  long regRet;
  cbData = sizeof(driver);
#if defined(_WIN64)
  regRet = RegGetValue(HKEY_LOCAL_MACHINE,
                       L"SOFTWARE\\ODBC\\ODBCINST.INI\\OmniSciDriver",
                       L"Driver",
                       RRF_RT_ANY,
                       &type,
                       driver,
                       &cbData);
#elif defined(_WIN32)
  regRet = RegGetValue(HKEY_LOCAL_MACHINE,
                       L"SOFTWARE\\WOW6432Node\\ODBC\\ODBCINST.INI\\OmniSciDriver",
                       L"Driver",
                       RRF_RT_ANY,
                       &type,
                       driver,
                       &cbData);
#endif
  CString driverVersion("v");
  driverVersion += OMNISCI_ODBC_VERSION;
  SetDlgItemText(in_dialogHandle, IDC_STATIC_VERSION, driverVersion);

  ULResourceHelper::LoadStringResource(IDS_BUTTON_TEST, string);
  SetDlgItemText(in_dialogHandle, IDC_BUTTON_TEST, string);

  ULResourceHelper::LoadStringResource(IDS_BUTTON_OK, string);
  SetDlgItemText(in_dialogHandle, IDOK, string);

  ULResourceHelper::LoadStringResource(IDS_BUTTON_CANCEL, string);
  SetDlgItemText(in_dialogHandle, IDCANCEL, string);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void ULMainDialog::SaveSettings(HWND in_dialogHandle, bool in_savePassword) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "SaveSettings");

  config->SetDSN(GetEditText(in_dialogHandle, IDC_EDIT_DSN));
  config->SetDescription(GetEditText(in_dialogHandle, IDC_EDIT_DESC));
  //   config->SetLanguage(GetEditText(in_dialogHandle, IDC_EDIT_LNG));
  config->SetUser(GetEditText(in_dialogHandle, IDC_EDIT_USER));
  std::vector<std::string> hostp;
  std::string hostStr = GetEditText(in_dialogHandle, IDC_EDIT_HOST).GetAsPlatformString();
  boost::algorithm::split(hostp, hostStr, boost::algorithm::is_any_of(":"));
  if (hostp.size() == 2)
    config->SetPort(simba_wstring(hostp[1]));
  else
    config->SetPort(L"6274");
  config->SetServer(simba_wstring(hostp[0]));
  config->SetDatabase(GetEditText(in_dialogHandle, IDC_EDIT_DATABASE));
  config->SetMaxRows(GetEditText(in_dialogHandle, IDC_EDIT_MAX_ROWS));
  config->SetConnectionTimeout(GetEditText(in_dialogHandle, IDC_EDIT_CONNECTION_TIMEOUT));
  config->SetCACertPath(GetEditText(in_dialogHandle, IDC_PATH_TO_CA));
  if (in_savePassword) {
    // Ensure the password is passed back to the connection.
    config->SetPassword(GetEditText(in_dialogHandle, IDC_EDIT_PWD));
    if (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_ANONYMOUS_SERVER)) {
      config->SetAllowAnonymousServer("true");
    } else {
      config->SetAllowAnonymousServer("false");
    }
    config->SetAllowTextEscape(
        (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_ESCAPE_CHAR)) ? L"true"
                                                                     : L"false");
    config->SetAllowSchemaPlaceHolder(
        (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_USE_SCHEMA_PLACEHOLDER))
            ? L"true"
            : L"false");

    if (BST_CHECKED == IsDlgButtonChecked(in_dialogHandle, IDC_RADIO_BINARY)) {
      config->SetProtocol(L"BINARY");
    } else if (BST_CHECKED == IsDlgButtonChecked(in_dialogHandle, IDC_RADIO_BINARY_ENC)) {
      config->SetProtocol(L"BINARY_SSL");
    } else if (BST_CHECKED == IsDlgButtonChecked(in_dialogHandle, IDC_RADIO_HTTP)) {
      config->SetProtocol(L"HTTP");
    } else if (BST_CHECKED == IsDlgButtonChecked(in_dialogHandle, IDC_RADIO_HTTPS)) {
      config->SetProtocol(L"HTTPS");
    }
  }
}
