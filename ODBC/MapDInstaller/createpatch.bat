cd ..
devenv "MapD_vs2015.sln" /rebuild "Release_MTDLL|Win32"
devenv "MapD_vs2015.sln" /rebuild "Release_MTDLL|x64"
rem "C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\MSBuild\15.0\Bin\amd64\msbuild.exe" /p:Configuration=Release_MTDLL;Platform=Win32 MapD_vs2015.sln
rem "C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\MSBuild\15.0\Bin\amd64\msbuild.exe" /p:Configuration=Release_MTDLL;Platform=x64 MapD_vs2015.sln
cd mapdinstaller
devenv MapDInstaller.sln /rebuild "Release|x64"
chmod 4777 c:/mapd/odbc/installer/setup.exe
del /q c:\mapd\odbc\installer\mapdinstaller.zip 
C:\Progra~1\7-Zip\7z  a -r c:\mapd\odbc\installer\mapdinstaller.zip -w c:\mapd\odbc\installer\*.xml c:\mapd\odbc\installer\*.dll c:\mapd\odbc\installer\*.exe c:\mapd\odbc\installer\*.txt -mem=AES256
