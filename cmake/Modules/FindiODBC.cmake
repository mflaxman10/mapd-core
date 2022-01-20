#.rst:
# FindiODBC.cmake
# -------------
#
# Find a iODBC installation.
#
# This module finds if iODBC is installed and selects a default
# configuration to use.
#
# find_package(iODBC ...)
#
#
# The following variables control which libraries are found::
#
#   iODBC_USE_STATIC_LIBS  - Set to ON to force use of static libraries.
#
# The following are set after the configuration is done:
#
# ::
#
#   iODBC_FOUND            - Set to TRUE if iODBC was found.
#   iODBC_INCLUDE_DIRS     - Include directories
#   iODBC_LIBRARIES        - Path to the iODBC libraries.
#   iODBC_LIBRARY_DIRS     - compile time link directories
#
#
# Sample usage:
#
# ::
#
#    find_package(iODBC)
#    if(iODBC_FOUND)
#      target_link_libraries(<YourTarget> ${iODBC_LIBRARIES})
#    endif()

if(iODBC_USE_STATIC_LIBS)
  set(_CMAKE_FIND_LIBRARY_SUFFIXES ${CMAKE_FIND_LIBRARY_SUFFIXES})
  set(CMAKE_FIND_LIBRARY_SUFFIXES .lib .a ${CMAKE_FIND_LIBRARY_SUFFIXES})
endif()

find_library(iodbc_LIBRARY
  NAMES iodbc
  HINTS ENV LD_LIBRARY_PATH
  HINTS ENV DYLD_LIBRARY_PATH
  PATHS
  /usr/lib
  /usr/local/lib
  /usr/local/homebrew/lib
  /opt/local/lib)

find_library(iodbcinst_LIBRARY
  NAMES iodbcinst
  HINTS ENV LD_LIBRARY_PATH
  HINTS ENV DYLD_LIBRARY_PATH
  PATHS
  /usr/lib
  /usr/local/lib
  /usr/local/homebrew/lib
  /opt/local/lib)

find_path(iODBC_INCLUDE_DIR
  NAMES sql.h
  HINTS ${iodbc_LIBRARY}/../../include
  PATHS
  /usr/include
  /usr/local/include
  /usr/local/homebrew/include
  /opt/local/include)

get_filename_component(iODBC_LIBRARY_DIR ${iodbc_LIBRARY} DIRECTORY)
# Set standard CMake FindPackage variables if found.
set(iODBC_LIBRARIES ${iodbc_LIBRARY} ${iodbcinst_LIBRARY})
set(iODBC_INCLUDE_DIRS ${iODBC_INCLUDE_DIR})
set(iODBC_LIBRARY_DIRS ${iODBC_LIBRARY_DIR})

if(iODBC_USE_STATIC_LIBS)
  set(CMAKE_FIND_LIBRARY_SUFFIXES ${_CMAKE_FIND_LIBRARY_SUFFIXES})
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(iODBC REQUIRED_VARS iodbc_LIBRARY iodbcinst_LIBRARY iODBC_INCLUDE_DIR)
