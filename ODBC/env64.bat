set PATH=%PATH%;c:\opt\Vim\Vim81;c:\Users\mapd\script;c:\opt\nasm;
set PATH=%PATH%;c:\opt\thrift-0.10.0\;c:\opt\cmake\bin;
set PATH=%PATH%;c:\opt\Python27

:: lib event is needed for thrift build - seems to only be an include file
set LIBEVENT_ROOT=c:\opt\libevent-2.1.8-stable
:: lib openssl is needed for thrift build
set OPENSSL_ROOT_DIR=c:\opt\openssl\x64

::BOOST_ROOT is needed by thrift and must point to include
set BOOST_ROOT=c:\opt\boost\boost_1_68_0\include\boost-1_68
::BOOST_LIB used in mapd build and is common to 32/64 bit
set BOOST=c:\opt\boost\boost_1_68_0

set THRIFT_ROOT=c:\opt\thrift\0.10.0\

set SIMBAENGINE_DIR=C:\opt\Simba\SimbaEngineSDK\10.1\DataAccessComponents
set SIMBAENGINE_THIRDPARTY_DIR=C:\opt\Simba\SimbaEngineSDK\10.1\DataAccessComponents\ThirdParty

echo "C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\Common7\IDE\devenv.exe"

set PATH=%PATH%;C:\opt\Strawberry64\perl\bin

echo "C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\Common7\IDE\devenv.exe"
"C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\VC\Auxiliary\Build\vcvars64.bat"

