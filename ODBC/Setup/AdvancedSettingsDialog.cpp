/*
 * Copyright 2022 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "AdvancedSettingsDialog.h"

#include "DSIFileLogger.h"
#include "NumberConverter.h"
#include "ULDialogConsts.h"
#include "ULResourceHelper.h"
#include "ULSetupException.h"
#include "resource.h"

#include <atlstr.h>
#include <shlobj.h>

using namespace Simba::UltraLight;
using namespace std;

bool AdvancedConfigDialog::Show(HWND in_parentWindow,
                                ULDSNConfiguration& in_configSettings) {
  // in_configSettings.GetLog()->LogFunctionEntrance(
  // "OmniSci::ODBCDriver", "AdvancedConfigDialog", "Show");

  return (false != DialogBoxParam(ULResourceHelper::GetModuleInstance(),
                                  MAKEINTRESOURCE(IDD_ADVANCED_DIALOG),
                                  in_parentWindow,
                                  reinterpret_cast<DLGPROC>(ActionProc),
                                  reinterpret_cast<LPARAM>(&in_configSettings)));
}

// Private
// =========================================================================================
////////////////////////////////////////////////////////////////////////////////////////////////////
INT_PTR AdvancedConfigDialog::ActionProc(HWND hwndDlg,
                                         UINT message,
                                         WPARAM wParam,
                                         LPARAM lParam) {
  INT_PTR returnValue = static_cast<INT_PTR>(true);

  try {
    switch (message) {
      case WM_INITDIALOG: {
        Initialize(hwndDlg, lParam);
        break;
      }

      case WM_COMMAND: {
        // The user has done some action on the dialog box.
        switch (LOWORD(wParam)) {
          case IDOK: {
            DoOkAction(hwndDlg);
            break;
          }

          case IDCANCEL: {
            DoCancelAction(hwndDlg);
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
        break;
      }

      default: {
        returnValue = static_cast<INT_PTR>(false);
        break;
      }
    }
  } catch (...) {
  }

  return returnValue;
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void AdvancedConfigDialog::DoCancelAction(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "AdvancedConfigDialog", "DoCancelAction");

  EndDialog(in_dialogHandle, false);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void AdvancedConfigDialog::DoOkAction(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "AdvancedConfigDialog", "DoOkAction");

  // Record the logging level
  LRESULT index =
      SendDlgItemMessage(in_dialogHandle, IDC_COMBO_LOGLEVEL, CB_GETCURSEL, 0, 0);

  SaveSettings(in_dialogHandle);
  EndDialog(in_dialogHandle, true);
}

////////////////////////////////////////////////////////////////////////////////////////////////////
void AdvancedConfigDialog::Initialize(HWND in_dialogHandle, LPARAM in_lParam) {
  ULDSNConfiguration* settings = reinterpret_cast<ULDSNConfiguration*>(in_lParam);
  assert(settings);
  SetProp(in_dialogHandle, CONF_PROP, reinterpret_cast<HANDLE>(settings));

  std::string xxx = settings->GetUseSchemaPlaceHolder().GetAsPlatformString();

  CheckDlgButton(
      in_dialogHandle,
      IDC_CHECK_BLANK_SCHEMA_NAME,
      (settings->GetUseSchemaPlaceHolder() == L"true") ? BST_CHECKED : BST_UNCHECKED);

  CheckDlgButton(
      in_dialogHandle,
      IDC_CHECK_SINGLE_QUOTE_ESCAPE,
      (settings->GetAllowQuoteTextEscape() == L"true") ? BST_CHECKED : BST_UNCHECKED);

  CheckDlgButton(
      in_dialogHandle,
      IDC_CHECK_LF_ESCAPE,
      (settings->GetAllowLFTextEscape() == L"true") ? BST_CHECKED : BST_UNCHECKED);

  CheckDlgButton(
      in_dialogHandle,
      IDC_CHECK_SQLPREPARE,
      (settings->GetAllowSqlPrepare() == L"true") ? BST_CHECKED : BST_UNCHECKED);
}

void AdvancedConfigDialog::SaveSettings(HWND in_dialogHandle) {
  ULDSNConfiguration* config = GET_CONFIG(in_dialogHandle, ULDSNConfiguration);
  assert(config);

  config->GetLog()->LogFunctionEntrance(
      "OmniSci::ODBCDriver", "ULMainDialog", "SaveSettings");

  config->SetAllowQuoteTextEscape(
      (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_SINGLE_QUOTE_ESCAPE)) ? L"true"
                                                                           : L"false");
  config->SetAllowSchemaPlaceHolder(
      (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_BLANK_SCHEMA_NAME)) ? L"true"
                                                                         : L"false");
  config->SetAllowLFTextEscape(
      (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_LF_ESCAPE)) ? L"true" : L"false");
  config->SetAllowSQLPrepare(
      (IsDlgButtonChecked(in_dialogHandle, IDC_CHECK_SQLPREPARE)) ? L"true" : L"false");
}
