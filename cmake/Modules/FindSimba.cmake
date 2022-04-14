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
#   Simba_LIBS             - list of required libraries (no paths)
#   Simba_LIBRARIES        - list of required libraries wih paths 
#   Simba_3RD_ICU_DIR      - path to Simba ICU libraries
#   Simba_LIBRARY_DIR      - path to Simba libraries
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

set(SIMBAENGINE_DIR $ENV{SIMBAENGINE_DIR})
set(SIMBAENGINE_THIRDPARTY_DIR $ENV{SIMBAENGINE_THIRDPARTY_DIR})
if(NOT DEFINED SIMBAENGINE_DIR OR NOT DEFINED SIMBAENGINE_THIRDPARTY_DIR)
  message(ERROR " The environment variables SIMBAENGINE_DIR and SIMBAENGINE_THIRDPARTY_DIR must be set")
endif()
file(TO_CMAKE_PATH ${SIMBAENGINE_DIR} SIMBAENGINE_DIR)
file(TO_CMAKE_PATH ${SIMBAENGINE_THIRDPARTY_DIR} SIMBAENGINE_THIRDPARTY_DIR)

if (MSVC)
  if(NOT DEFINED RELEASE_TYPE)
    message(WARNING " RELEASE_TYPE should be set to release or debug. Default to debug")
    set(RELEASE_TYPE "debug")
  endif()
  if(NOT DEFINED BITNESS)
    message(WARNING " For a windows build 'BITNESS' must be set to either 32 or 64. Default to 64")
    set(local_bits "64")
  else()
    set(local_bits ${BITNESS})
  endif()
    # MAPD_VERSION_EXTRA and BITNESS set in top level CMakeLists file
    set(ARCH Windows_vs2015/${RELEASE_TYPE}${local_bits}md)
else()
  set (ICU_IDX "53.1.x")
  if(NOT EXISTS ${SIMBAENGINE_THIRDPARTY_DIR}/icu/${ICU_IDX})
    set (ICU_IDX "58.2.x")
  endif()
  if(NOT EXISTS ${SIMBAENGINE_THIRDPARTY_DIR}/icu/${ICU_IDX})
    set (ICU_IDX "58.3.x")
  endif()
  message(STATUS "Setting Simba thirdparty ICU_IDX to ${ICU_IDX}")
  set(ARCH Linux_x86_gcc/release64)
  if(NOT EXISTS ${SIMBAENGINE_DIR}/Lib/${ARCH})
    set(ARCH Linux_x86_gcc5/release64)
  endif()
  message(STATUS  "Simba architecture set to ${SIMBAENGINE_DIR}/Lib/${ARCH}")
  if(NOT EXISTS ${SIMBAENGINE_DIR}/Lib/${ARCH})
    message(WARNING  "Can not find appropriate Simba architecture ${SIMBAENGINE_DIR}/Lib/${ARCH}")
  endif()
endif()

set(Simba_LIBRARY_DIR ${SIMBAENGINE_DIR}/Lib/${ARCH})
set(Simba_3RD_ICU_DIR ${SIMBAENGINE_THIRDPARTY_DIR}/icu/${ICU_IDX}/${ARCH}/lib)

macro(find_simba_lib libname)
  find_library(${libname}_LIBRARY
    NAMES ${libname}
    HINTS ${Simba_LIBRARY_DIR} ${Simba_3RD_ICU_DIR}
    NO_DEFAULT_PATH
  )
  set(Simba_LIBRARIES ${Simba_LIBRARIES} ${${libname}_LIBRARY})
endmacro()

if (MSVC)
	set(Simba_LIBS SimbaDSI SimbaODBC SimbaSupport)
else()
  set(Simba_LIBS SimbaDSI SimbaSupport AEProcessor
    Core DSIExt Executor Parser SimbaODBC
    sicudata_sb64 sicui18n_sb64 sicuuc_sb64)
endif()

foreach(LL ${Simba_LIBS})
	find_simba_lib(${LL})
endforeach()

macro(find_simba_incs headername)
find_path(${headername}_INCLUDE_DIR_X
  NAME ${headername}
  HINTS ENV SIMBAENGINE_DIR
  PATH_SUFFIXES
  Include Include/DSI Include/DSI/Client Include/Server
  PATH_SUFFIXES
  Include/Support Include/Support/TypedDataWrapper Include/Support/Exceptions
  PATH_SUFFIXES
  Include/SQLEngine Include/SQLEngine/DSIExt Include/SQLEngine/AETree
  PATH_SUFFIXES
  ThirdParty ThirdParty/iODBC
  NO_DEFAULT_PATH
)
set(Simba_INCLUDE_DIRS ${Simba_INCLUDE_DIRS} ${${headername}_INCLUDE_DIR_X})
endmacro()


set(Simba_include_seeds sbext.h Client Exceptions AETree ServerAPI.h
TypeDefines.h AEAdd.h DSIExtIndex.h ErrorException.h DSIMetadataSource.h BadDefaultParamException.h)
# if not windows add sql.h to the discovery
if(NOT MSVC)
	set(Simba_include_seeds ${Simba_include_seeds} sql.h)
endif()
foreach(II ${Simba_include_seeds})
	find_simba_incs(${II})
endforeach()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Simba REQUIRED_VARS Simba_LIBS Simba_LIBRARIES Simba_3RD_ICU_DIR Simba_LIBRARY_DIR Simba_INCLUDE_DIRS)
