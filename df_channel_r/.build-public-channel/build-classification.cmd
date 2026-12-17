@echo off
call "D:\software\visual studio 2022\data\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul
if errorlevel 1 exit /b 1
cl /nologo /EHsc /W4 /std:c++14 /I..\include ..\tests\channel_script_classification_test.cpp ..\src\script_store.cpp ..\src\protocol.cpp /Fe:channel_script_classification_test.exe
exit /b %errorlevel%
