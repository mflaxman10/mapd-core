#.rst:
# FindSimba.cmake
# -------------
#
# Find a Simba installation.
#
# This module finds if Google Simba is installed and selects a default
# configuration to use.
#
# find_package(Simba ...)
#
# The following are set after the configuration is done:
#
# ::
#
#   Simba_FOUND            - Set to TRUE if Simba was found.
#   Simba_INCLUDE_DIRS     - Include directories
#   Simba_LIBRARIES        - Path to the Simba libraries.
#   Simba_LIBRARY_DIRS     - compile time link directories
#
#
# Sample usage:
#
# ::
#
#    find_package(Simba)
#    if(Simba_FOUND)
#      target_link_libraries(<YourTarget> ${Simba_LIBRARIES})
#    endif()

macro(find_simba_lib libname)
  find_library(${libname}_LIBRARY
    NAMES ${libname}
    HINTS ENV SIMBAENGINE_DIR
    PATH_SUFFIXES
    Lib/Linux_x86_gcc/release64
    NO_DEFAULT_PATH
  )
  set(Simba_LIBRARIES ${Simba_LIBRARIES} ${${libname}_LIBRARY})
endmacro()

macro(find_simba_thirdparty_lib varname libname)
  find_library(${varname}_LIBRARY
    NAMES ${libname}
    HINTS ENV SIMBAENGINE_DIR
    HINTS ENV SIMBAENGINE_THIRDPARY_DIR
    PATH_SUFFIXES
    ThirdParty/icu/53.1.x/Linux_x86_gcc/release64/lib
    NO_DEFAULT_PATH
  )
  set(Simba_LIBRARIES ${Simba_LIBRARIES} ${${varname}_LIBRARY})
endmacro()

find_simba_lib(SimbaDSI)
find_simba_lib(SimbaSupport)
find_simba_lib(AEProcessor)
find_simba_lib(Core)
find_simba_lib(DSIExt)
find_simba_lib(Executor)
find_simba_lib(Parser)
find_simba_lib(SimbaODBC)

find_simba_thirdparty_lib(icudata sicudata_sb64)
find_simba_thirdparty_lib(icui18n sicui18n_sb64)
find_simba_thirdparty_lib(icuuc sicuuc_sb64)

find_path(Simba_INCLUDE_DIR
  NAMES sbext.h
  HINTS ENV SIMBAENGINE_DIR
  PATH_SUFFIXES
  Include
  NO_DEFAULT_PATH
)
find_path(Simba_THIRDPARTY_INCLUDE_DIR
  NAMES odbcheaders/sql.h
  HINTS $ENV{SIMBAENGINE_THIRDPARTY_DIR}
  $ENV{SIMBAENGINE_DIR}/ThirdParty
  NO_DEFAULT_PATH
)

get_filename_component(Simba_LIBRARY_DIR ${SimbaODBC_LIBRARY} DIRECTORY)
# Set standard CMake FindPackage variables if found.
set(Simba_INCLUDE_DIRS ${Simba_INCLUDE_DIR} ${Simba_THIRDPARTY_INCLUDE_DIR})
set(Simba_LIBRARY_DIRS ${Simba_LIBRARY_DIR})

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Simba REQUIRED_VARS SimbaODBC_LIBRARY Simba_INCLUDE_DIR)
