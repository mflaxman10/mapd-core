//==================================================================================================
///  @file ULResourceHelper.h
///
///  Definition of the class ULResourceHelper.
///
///  Copyright (C) 2014 Simba Technologies Incorporated.
//==================================================================================================

#ifndef _SIMBA_ULTRALIGHT_ULRESOURCEHELPER_H_
#define _SIMBA_ULTRALIGHT_ULRESOURCEHELPER_H_

#include "UltraLight.h"

#include <atlstr.h>

namespace Simba
{
namespace UltraLight
{
    /// @brief Helper class to load resource strings from the String table.
    class ULResourceHelper
    {
    // Public ======================================================================================
    public:
        /// @brief Loads the specified string from the resource's String table.
        ///
        /// @param in_resourceStringId      The integer identifier of the string to be loaded.
        /// 
        /// @return The string corresponding to the given identifier.
        static simba_wstring LoadStringResource(UINT in_resourceStringId);

        /// @brief Loads the specified string from the resource's String table.
        ///
        /// @param in_resourceStringId      The integer identifier of the string to be loaded.
        /// @param out_string               The string corresponding to the given identifier.
        static void LoadStringResource(UINT in_resourceStringId, CString& out_string);

        /// @brief Gets the handle of this DLL module.
        /// 
        /// @return The handle of this DLL module.
        static HINSTANCE GetModuleInstance();
    };
}
}

#endif
