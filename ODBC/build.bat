@echo on
setlocal EnableExtensions DisableDelayedExpansion
call c:\users\mapd\scripts\env64.bat

set BUILD_DIR=C:\Users\mapd\source\mapd-core-internal\ODBC
cd %BUILD_DIR%
dir
set CMAKE_BUILD_DIR=XXX
mkdir %CMAKE_BUILD_DIR%
cd %CMAKE_BUILD_DIR%
cmake ..
cd ..
devenv MapD_vs2015.sln /Clean
devenv MapD_vs2015.sln /Build "Release|x64"
x64\Release\odbc_test --host "kali.mapd.com"

echo "DONE"
