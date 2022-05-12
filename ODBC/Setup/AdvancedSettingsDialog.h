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

#pragma once

#include "ULBaseDialog.h"
#include "ULDSNConfiguration.h"

namespace Simba {
namespace UltraLight {

class AdvancedConfigDialog : public ULBaseDialog {
  // Public
  // ======================================================================================
 public:
  /// @brief Constructor.
  AdvancedConfigDialog() {}
  static bool Show(HWND in_parentWindow, ULDSNConfiguration& in_configSettings);

 private:
  static INT_PTR ActionProc(HWND hwndDlg, UINT message, WPARAM wParam, LPARAM lParam);
  static void DoCancelAction(HWND in_dialogHandle);
  static void DoOkAction(HWND in_dialogHandle);
  static void Initialize(HWND in_dialogHandle, LPARAM in_lParam);
  static void SaveSettings(HWND in_dialogHandle);
};
}  // namespace UltraLight
}  // namespace Simba
