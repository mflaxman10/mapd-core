cd ..
rem devenv "MapD_vs2015.sln" /rebuild "Release_MTDLL|Win32"
rem devenv "MapD_vs2015.sln" /rebuild "Release_MTDLL|x64"
"C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\MSBuild\15.0\Bin\amd64\msbuild.exe" /p:Configuration=Release_MTDLL;Platform=Win32 MapD_vs2015.sln
"C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\MSBuild\15.0\Bin\amd64\msbuild.exe" /p:Configuration=Release_MTDLL;Platform=x64 MapD_vs2015.sln
cd mapdinstaller
rem devenv MapDInstaller.sln /rebuild "Release|x64"
"C:\Program Files (x86)\Microsoft Visual Studio\2017\Professional\MSBuild\15.0\Bin\amd64\msbuild.exe" /p:Configuration=Release;Platform=x64 MapDInstaller.sln
del /q c:\mapd\odbc\installer\mapdinstaller.zip 
7z  a -r c:\mapd\odbc\installer\mapdinstaller.zip -w c:\mapd\odbc\installer\*.xml c:\mapd\odbc\installer\*.dll c:\mapd\odbc\installer\*.exe c:\mapd\odbc\installer\*.txt -mem=AES256
