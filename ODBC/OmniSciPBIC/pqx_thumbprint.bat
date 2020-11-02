@echo off
rem default to as 2017 64 bit visual studio install
rem add grep etal to path
set PATH=%PATH%;c:\PROGRA~2\MICROS~1\2019\Professional\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\TEAMEX~1\Git\usr\bin 
set BUILD_DIR=%1
\opt\makePQX\MakePQX_1.0\MakePQX_Release\MakePQX.exe verify %BUILD_DIR%\OmniSciPBIC.pqx | sed -n "/^.*Thumbprint/ s/^.*Thumbprint\": \"//p" | sed "s/\",//" 
