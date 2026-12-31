@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
rc /nologo viewer.rc
if errorlevel 1 exit /b 1
cl /nologo /EHsc /O2 /MT /DUNICODE /D_UNICODE viewer.cpp viewer.res /link /out:"PC TV.exe" user32.lib gdi32.lib ole32.lib oleaut32.lib strmiids.lib

