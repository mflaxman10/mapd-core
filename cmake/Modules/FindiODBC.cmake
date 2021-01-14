#.rst:
# FindiODBC.cmake
# -------------
#
# Find a iODBC installation.
#
# This module finds if iODBC
# configuration to use.
#
# find_package(iODBC ...)
#
# The following are set after the configuration is done:
#
# ::
#
#   iODBC_FOUND            - Set to TRUE if iODBC was found.
#   iODBC_INCLUDE_DIRS     - Include directories
#   iODBC_LIBRARIES        - fully qualified list of libraries 
#
#
# Sample usage:
#
# ::
#
#    find_package(iODBC)
#
# Sets:
#	iODBC_INCLUDE_DIR
#	iODBC_LIBRARIESS
#

find_path(iODBC_INCLUDE_DIR
  NAMES sql.h
  HINTS $ENV{iODBC}
  $ENV{iODBC}/include
  NO_DEFAULT_PATH
)

macro(find_lib libname)
  find_library(${libname}_LIBRARY
    NAMES ${libname}
    HINTS ENV iODBC
    PATH_SUFFIXES lib
    NO_DEFAULT_PATH
  )
  set(iODBC_LIBRARIES ${iODBC_LIBRARIES} ${${libname}_LIBRARY})
endmacro()

find_lib(iodbc)
find_lib(iodbcinst)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(iODBC REQUIRED_VARS iODBC_LIBRARIES iODBC_INCLUDE_DIR)
