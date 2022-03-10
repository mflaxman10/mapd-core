echo off
set BITNESS=64
if [%1] == [32] goto X32
if [%1] == [64] goto X64
goto BADEND
:X32
set BITNESS=32
goto second_arg

:X64
set BITNESS=64
goto second_arg

:second_arg
if [%2] == [2017] goto X2017
if [%2] == [2019] goto X2019
goto BADEND
:X2017
set VS_VERSION=2017
goto third_arg
:X2019
set VS_VERSION=2019
goto third_arg

:third_arg
if [%3] == [c] goto XCOMMUNITY
if [%3] == [p] goto XPROFESSIONAL
goto BADEND
:XCOMMUNITY
set VS_TYPE=Community
goto body
:XPROFESSIONAL
set VS_TYPE=Professional
goto body

:body
echo Building for %BITNESS%
rem put cmake bin early to aviod Chocolatey issues
set PATH=c:\opt\cmake\bin\;%PATH%;c:\opt\thrift\0.11.0\x64\bin;
set PATH=%PATH%;c:\opt\Python27
set PATH=%PATH%;c:\opt\7-Zip

:: lib event is needed for thrift build - seems to only be an include file
set LIBEVENT_ROOT=c:\opt\libevent-2.1.8-stable
:: lib openssl is needed for thrift build
set OPENSSL_ROOT_DIR=c:\opt\openssl\x%BITNESS%

::BOOST_ROOT is needed by thrift and must point to include
set BOOST_ROOT=c:\opt\boost\boost_1_68_0\include\boost-1_68
::BOOST_LIB used in mapd build and is common to 32/64 bit
set BOOST=c:\opt\boost\boost_1_68_0

set THRIFT_ROOT=c:\opt\thrift\0.11.0\
set THRIFT_LIB_ROOT=%THRIFT_ROOT%\x%BITNESS%\

set SIMBAENGINE_DIR=C:\opt\Simba\SimbaEngineSDK\10.1\DataAccessComponents
set SIMBAENGINE_THIRDPARTY_DIR=C:\opt\Simba\SimbaEngineSDK\10.1\DataAccessComponents\ThirdParty
set PATH=%PATH%;C:\opt\Strawberry%BITNESS%\perl\bin

call "C:\Program Files (x86)\Microsoft Visual Studio\%VS_VERSION%\%VS_TYPE%\VC\Auxiliary\Build\vcvars%BITNESS%.bat"
goto endend

:badend
echo Invalid params supplied can not build environment bitness - [%1] vs version - [%2] vs release [%3]

:endend
echo "Done"
