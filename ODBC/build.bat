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
echo Done 64
call odbcversion.bat
cd ..

:COPY_PART
call env.bat 64 %VS_RELEASE% %VST%
cd %1
cd installer 
if EXIST xxxInstaller rd/s/q xxxInstaller
mkdir xxxInstaller
cd xxxInstaller
cmake -G "NMake Makefiles" ..
nmake 

echo Done Installer
copy ..\..\xxx32\OmniSciODBC32.dll
copy ..\..\xxx64\OmniSciODBC64.dll
copy ..\..\xxx64\examples\connection_test.exe
if EXIST OmniSciPBIC rd/s/q OmniSciPBIC
mkdir OmniSciPBIC
copy ..\..\OmniSciPBIC\OmniSciPBIC.mez OmniSciPBIC\.
set KEY_DIR=\users\%USERNAME%\PBIC_KEY
if not EXIST %KEY_DIR% mkdir %KEY_DIR%
copy ..\..\OmniSciPBIC\x509.conf %KEY_DIR%\.
call ..\..\OmniSciPBIC\pqx_signer.bat %KEY_DIR% OmniSciPBIC\.
call ..\..\OmniSciPBIC\pqx_thumbprint.bat OmniSciPBIC\. > OmniSciPBIC\thumbprint.dat
copy ..\..\OmniSciPBIC\PBIC_README.md OmniSciPBIC\.
copy ..\..\OmniSciPBIC\LICENSE OmniSciPBIC\.
copy ..\..\OmniSciAlteryx\OmniSciODBC64.lua

echo Copy Simba 3rd party
copy %SIMBAENGINE_THIRDPARTY_DIR%\openssl\1.1.0\Windows_vs2015\release64md\bin\libcrypto-1_1-x64.dll
copy %SIMBAENGINE_THIRDPARTY_DIR%\openssl\1.1.0\Windows_vs2015\release64md\bin\libssl-1_1-x64.dll

copy %SIMBAENGINE_THIRDPARTY_DIR%\openssl\1.1.0\Windows_vs2015\release32md\bin\libcrypto-1_1.dll
copy %SIMBAENGINE_THIRDPARTY_DIR%\openssl\1.1.0\Windows_vs2015\release32md\bin\libssl-1_1.dll

copy %SIMBAENGINE_THIRDPARTY_DIR%\icu\53.1.x\Windows_vs2015\release64md\lib\sbicudt53_64.dll
copy %SIMBAENGINE_THIRDPARTY_DIR%\icu\53.1.x\Windows_vs2015\release64md\lib\sbicuin53_64.dll
copy %SIMBAENGINE_THIRDPARTY_DIR%\icu\53.1.x\Windows_vs2015\release64md\lib\sbicuuc53_64.dll

copy %SIMBAENGINE_THIRDPARTY_DIR%\icu\53.1.x\Windows_vs2015\release32md\lib\sbicudt53_32.dll
copy %SIMBAENGINE_THIRDPARTY_DIR%\icu\53.1.x\Windows_vs2015\release32md\lib\sbicuin53_32.dll
copy %SIMBAENGINE_THIRDPARTY_DIR%\icu\53.1.x\Windows_vs2015\release32md\lib\sbicuuc53_32.dll
copy "%VCToolsRedistDir%"\vcredist_x*.exe
mkdir ErrorMessages
xcopy /s ..\..\DataAccessComponents\ErrorMessages ErrorMessages
del OmniSciInstall_*.zip
7z a -r OmniSciInstall_%OMNISCI_ODBC_VERSION%.zip -w *.lua *.xml *.dll installer.exe vcredist_x64.exe vcredist_x86.exe connection_test.exe OmniSciPBIC

del c:\PROGRA~1\OmniSci\ODBC\libs\OmniSciODBC32.dll
del c:\PROGRA~1\OmniSci\ODBC\libs\OmniSciODBC64.dll
copy OmniSciODBC32.dll c:\PROGRA~1\OmniSci\ODBC\libs
copy OmniSciODBC64.dll c:\PROGRA~1\OmniSci\ODBC\libs
cd %1
xxx64\odbc_test\odbc_test --host "forge.mapd.com" --port 9091  --gtest_filter="-*10*"
xxx32\odbc_test\odbc_test --host "forge.mapd.com" --port 9091  --gtest_filter="-*10*"
goto endend

:err
echo Need build dir as a parameter
goto endend

:endend
echo "DONE"
