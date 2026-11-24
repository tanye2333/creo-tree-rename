@echo off
call "E:\Desktop pet\tools\msvc\VC\Auxiliary\Build\vcvars64.bat" >nul
set "TK=D:\Program Files\PTC\Creo 12.4.0.0\Common Files\protoolkit"
cd /d "%~dp0..\build"
cl /nologo /MT /EHsc /std:c++17 /utf-8 /DPRO_MACHINE=36 /DPRO_OS=4 /I"%TK%\includes" ..\tests\integration.cpp ..\src\rename.cpp /link /LIBPATH:"%TK%\x86e_win64\lib" protoolkit_NU.lib pt_asynchronous.lib ucore.lib udata.lib kernel32.lib user32.lib wsock32.lib advapi32.lib mpr.lib winspool.lib netapi32.lib psapi.lib gdi32.lib shell32.lib comdlg32.lib ole32.lib ws2_32.lib


