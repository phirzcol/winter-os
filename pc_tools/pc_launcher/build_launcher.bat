@echo off
setlocal
set CSC=C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe
if not exist "%CSC%" set CSC=C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe
echo Building PC Launcher (pc_launcher.exe)...
"%CSC%" /nologo /target:winexe /optimize+ /unsafe /platform:x64 /out:"%~dp0pc_launcher.exe" ^
  /r:System.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll ^
  "%~dp0GuestMem.cs" "%~dp0Rv32Cpu.cs" "%~dp0Win32Io.cs" "%~dp0PappHost.cs" "%~dp0PappLoader.cs" "%~dp0Program.cs"
if errorlevel 1 (
    echo BUILD FAILED!
    exit /b 1
)
echo Built "%~dp0pc_launcher.exe" OK!
