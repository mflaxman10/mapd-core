@echo on
setlocal EnableExtensions DisableDelayedExpansion
if ["%1"] == [""] goto err
if NOT EXIST %1 goto err
echo %1

set VS_RELEASE=2017
if ["%2"] == ["2019"] goto X2019
goto NEXT_ARG
:X2019
set VS_RELEASE=2019

:NEXT_ARG
set VST=p
if ["%3"] == ["c"] goto XCOMMUNITY
goto DONE_ARGS
:XCOMMUNITY
set VST=c

:DONE_ARGS
echo ############### Building  with Visual Studio %VS_RELEASE% %VST% ################
rem goto COPY_PART
cd %1
call env.bat 32 %VS_RELEASE% %VST%
cd %1
if EXIST xxx32 rd/s/q xxx32
mkdir xxx32
cd xxx32
cmake -G "NMake Makefiles" ..
nmake 
echo Done 32
cd ..
:BIT64
call env.bat 64 %VS_RELEASE% %VST%
cd %1
if EXIST xxx64 rd/s/q xxx64
mkdir xxx64
cd xxx64
cmake -G "NMake Makefiles" ..
nmake 
cpack -G ZIP
echo Done 64

:INSTALLER_PART

rem TODO move to CMake
rem set KEY_DIR=\users\%USERNAME%\PBIC_KEY
rem if not EXIST %KEY_DIR% mkdir %KEY_DIR%
rem copy ..\..\OmniSciPBIC\x509.conf %KEY_DIR%\.
rem call ..\..\OmniSciPBIC\pqx_signer.bat %KEY_DIR% OmniSciPBIC\.
rem call ..\..\OmniSciPBIC\pqx_thumbprint.bat OmniSciPBIC\. > OmniSciPBIC\thumbprint.dat

del c:\PROGRA~1\HEAVY.AI\ODBC\libs\HEAVYAIODBC64.dll
del c:\PROGRA~1\HEAVY.AI\ODBC\libs\HEAVYAIODBC32.dll
copy ..\xxx32\HEAVYAIODBC32.dll c:\PROGRA~1\HEAVY.AI\ODBC\libs
copy HEAVYAIODBC64.dll c:\PROGRA~1\HEAVY.AI\ODBC\libs
cd %1
xxx64\odbc_test\odbc_test  --gtest_filter="-*10*"
xxx32\odbc_test\odbc_test  --gtest_filter="-*10*"
goto endend

:err
echo Need build dir as a parameter
goto endend

:endend
echo "DONE"
