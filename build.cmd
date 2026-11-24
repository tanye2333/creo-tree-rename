@echo off
setlocal
cd /d "%~dp0"
call "E:\Desktop pet\tools\msvc\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "TK=D:\Program Files\PTC\Creo 12.4.0.0\Common Files\protoolkit"
if not exist build mkdir build
if not exist bin mkdir bin
cd build
cl /nologo /MD /EHsc /W3 /std:c++17 /utf-8 /DPRO_MACHINE=36 /DPRO_OS=4 /I"%TK%\includes" /c ..\src\rename.cpp ..\src\plugin.cpp || exit /b 1
link /nologo /DLL /out:..\bin\TreeFileRename.dll plugin.obj rename.obj /LIBPATH:"%TK%\x86e_win64\lib" protk_dllmd_NU.lib ucore.lib udata.lib kernel32.lib user32.lib advapi32.lib mpr.lib netapi32.lib psapi.lib gdi32.lib shell32.lib comdlg32.lib ole32.lib ws2_32.lib winspool.lib || exit /b 1
