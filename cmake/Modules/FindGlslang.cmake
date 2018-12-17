# FindGlslang
# --------
#
# Find glslang and supporting Spirv libraries
#
# Result Variables
# ^^^^^^^^^^^^^^^^
#
# This module defines the following variables:
#
#   Glslang_INCLUDE_DIR - include directories for glslang
#   Glslang_LIBRARIES - libraries to link against
#   Glslang_FOUND - true if Glslang and Spir-V have been found and can be used

set(LibPaths
    /usr/lib
    /usr/local/lib)

find_library(Glslang_LIBRARY
             NAMES 
              glslang 
             HINTS 
              ENV LD_LIBRARY_PATH
             PATHS ${LibPaths})

find_library(OGLCompiler_LIBRARY
             NAMES 
              OGLCompiler
             HINTS 
              ENV LD_LIBRARY_PATH
             PATHS ${LibPaths})

find_library(OSDependent_LIBRARY
             NAMES 
              OSDependent
             HINTS 
              ENV LD_LIBRARY_PATH
             PATHS ${LibPaths})

find_library(SPIRV_LIBRARY
             NAMES 
              SPIRV
             HINTS 
              ENV LD_LIBRARY_PATH
             PATHS ${LibPaths})

find_library(SPIRV-Tools_LIBRARY
             NAMES 
              SPIRV-Tools
             HINTS 
              ENV LD_LIBRARY_PATH
             PATHS ${LibPaths})

find_library(SPIRV-Tools-opt_LIBRARY
             NAMES 
              SPIRV-Tools-opt
             HINTS 
              ENV LD_LIBRARY_PATH
             PATHS ${LibPaths})

find_path(Glslang_INCLUDE_DIR
          NAMES glslang/Public/ShaderLang.h
          HINTS ${Glslang_LIBRARY}/../../include
          PATHS
            /usr/include
            /usr/local/include
            /usr/local/homebrew/include
            /opt/local/include)

get_filename_component(Glslang_LIBRARY_DIR ${Glslang_LIBRARY} DIRECTORY)
get_filename_component(OGLCompiler_LIBRARY_DIR ${OGLCompiler_LIBRARY} DIRECTORY)
get_filename_component(OSDependent_LIBRARY_DIR ${OSDependent_LIBRARY} DIRECTORY)
get_filename_component(SPIRV_LIBRARY_DIR ${SPIRV_LIBRARY} DIRECTORY)
get_filename_component(SPIRV-Tools_LIBRARY_DIR ${SPIRV-Tools_LIBRARY} DIRECTORY)
get_filename_component(SPIRV-Tools-opt_LIBRARY_DIR ${SPIRV-Tools-opt_LIBRARY} DIRECTORY)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Glslang REQUIRED_VARS Glslang_LIBRARY Glslang_INCLUDE_DIR)
find_package_handle_standard_args(OGLCompiler REQUIRED_VARS OGLCompiler_LIBRARY)
find_package_handle_standard_args(OSDependent REQUIRED_VARS OSDependent_LIBRARY)
find_package_handle_standard_args(SPIRV REQUIRED_VARS SPIRV_LIBRARY)
find_package_handle_standard_args(SPIRV-Tools REQUIRED_VARS SPIRV-Tools_LIBRARY)
find_package_handle_standard_args(SPIRV-Tools-opt REQUIRED_VARS SPIRV-Tools-opt_LIBRARY)

if(Glslang_FOUND AND NOT TARGET glslang::glslang)
  add_library(glslang::glslang UNKNOWN IMPORTED)
  set_target_properties(glslang::glslang PROPERTIES
    IMPORTED_LOCATION "${Glslang_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${Glslang_INCLUDE_DIR}")
endif()

if(OGLCompiler_FOUND AND NOT TARGET glslang::OGLCompiler)
  add_library(glslang::OGLCompiler UNKNOWN IMPORTED)
  set_target_properties(glslang::OGLCompiler PROPERTIES
    IMPORTED_LOCATION "${OGLCompiler_LIBRARY}"
  )
endif()

if(OSDependent_FOUND AND NOT TARGET glslang::OSDependent)
  add_library(glslang::OSDependent UNKNOWN IMPORTED)
  set_target_properties(glslang::OSDependent PROPERTIES
    IMPORTED_LOCATION "${OSDependent_LIBRARY}"
  )
endif()

if(SPIRV_FOUND AND NOT TARGET glslang::SPIRV)
  add_library(glslang::SPIRV UNKNOWN IMPORTED)
  set_target_properties(glslang::SPIRV PROPERTIES
    IMPORTED_LOCATION "${SPIRV_LIBRARY}"
  )
endif()

if(SPIRV-Tools_FOUND AND NOT TARGET glslang::SPIRV-Tools)
  add_library(glslang::SPIRV-Tools UNKNOWN IMPORTED)
  set_target_properties(glslang::SPIRV-Tools PROPERTIES
    IMPORTED_LOCATION "${SPIRV-Tools_LIBRARY}"
  )
endif()

if(SPIRV-Tools-opt_FOUND AND NOT TARGET glslang::SPIRV-Tools-opt)
  add_library(glslang::SPIRV-Tools-opt UNKNOWN IMPORTED)
  set_target_properties(glslang::SPIRV-Tools-opt PROPERTIES
    IMPORTED_LOCATION "${SPIRV-Tools-opt_LIBRARY}"
  )
endif()

set(Glslang_LIBRARIES
  glslang::glslang
  glslang::OGLCompiler
  glslang::OSDependent
  glslang::SPIRV 
  glslang::SPIRV-Tools-opt
  glslang::SPIRV-Tools
)

mark_as_advanced(Glslang_INCLUDE_DIR Glslang_LIBRARY)
