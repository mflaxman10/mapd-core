@echo off
rem default to as 2017 64 bit visual studio install
rem add grep etal to path
set PATH=%PATH%;c:\PROGRA~2\MICROS~1\2019\Professional\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\TEAMEX~1\Git\usr\bin
set KEY_DIR=%1
set BUILD_DIR=%2
set PWDFLE=%KEY_DIR%\pwd.txt
echo changing to %KEY_DIR%
pushd %KEY_DIR%

if exist %PWDFLE% goto readpwd
set PASSWD=%random%%random%%random%
echo Generated passwd %PASSWD%
echo %PASSWD% > %PWDFLE%
del openssl.key
del openssl.crt
del openssl.pfx

openssl req -x509 -newkey rsa:4096 -sha256 -keyout openssl.key -out openssl.crt -days 600 -config x509.conf -passout pass:%PASSWD% 2> NUL
openssl pkcs12  --export -out openssl.pfx -inkey openssl.key -in openssl.crt  -passin pass:%PASSWD% -passout pass:%PASSWD% 2> NUL

:readpwd
echo passwd file %PWDFLE%
for /f %%x in (%PWDFLE%) do set PASSWD=%%x
echo Read passwd %PASSWD%

popd

\opt\makePQX\MakePQX_1.0\MakePQX_Release\MakePQX.exe pack -mz %BUILD_DIR%\OmniSciPBIC.mez -t %BUILD_DIR%\OmniSciPBIC.pqx
\opt\makePQX\MakePQX_1.0\MakePQX_Release\MakePQX.exe sign %BUILD_DIR%\OmniSciPBIC.pqx --certificate %KEY_DIR%\openssl.pfx --password %PASSWD%
