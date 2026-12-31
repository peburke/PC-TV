@echo off
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /EHsc /O2 /MT /DUNICODE /D_UNICODE probe.cpp /link /out:"probe.exe" user32.lib gdi32.lib ole32.lib oleaut32.lib strmiids.lib

