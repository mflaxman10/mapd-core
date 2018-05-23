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

set(ARCH Linux_x86_gcc/release64)
set(Simba_LIBRARY_DIR $ENV{SIMBAENGINE_DIR}/Lib/${ARCH})
set(Simba_3RD_ICU_DIR $ENV{SIMBAENGINE_THIRDPARTY_DIR}/icu/53.1.x/${ARCH}/lib)

macro(find_simba_lib libname)
  find_library(${libname}_LIBRARY
    NAMES ${libname}
    HINTS ${Simba_LIBRARY_DIR} ${Simba_3RD_ICU_DIR}
    NO_DEFAULT_PATH
  )
  set(Simba_LIBRARIES ${Simba_LIBRARIES} ${${libname}_LIBRARY})
endmacro()
set(Simba_LIBS SimbaDSI SimbaSupport AEProcessor
	Core DSIExt Executor Parser SimbaODBC
	sicudata_sb64 sicui18n_sb64 sicuuc_sb64)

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
TypeDefines.h AEAdd.h DSIExtIndex.h ErrorException.h sql.h DSIMetadataSource.h)
foreach(II ${Simba_include_seeds})
	find_simba_incs(${II})
endforeach()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Simba REQUIRED_VARS Simba_LIBS Simba_LIBRARIES Simba_3RD_ICU_DIR Simba_LIBRARY_DIR Simba_INCLUDE_DIRS)
