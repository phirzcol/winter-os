@echo off
setlocal
set CSC=C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe
if not exist "%CSC%" set CSC=C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe
echo Building WinterDeviceManager.exe (Companion Device Manager, Dynamic Sources ^& Turnkey Flasher)...
"%CSC%" /nologo /target:winexe /optimize+ /platform:x64 /out:"%~dp0WinterDeviceManager.exe" ^
  /r:System.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll ^
  "%~dp0DeviceModels.cs" "%~dp0DeviceManagerForm.cs"
if errorlevel 1 (
    echo BUILD FAILED!
    exit /b 1
)
echo Built "%~dp0WinterDeviceManager.exe" OK!
