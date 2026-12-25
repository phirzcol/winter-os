@echo off
setlocal
set CSC=C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe
if not exist "%CSC%" set CSC=C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe
echo Building Sprawl World Builder + 100%% Flyover Viewer...
"%CSC%" /nologo /target:winexe /optimize+ /unsafe /platform:x64 /out:"%~dp0sprawl_flyover.exe" ^
  /r:System.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll ^
  "%~dp0SprawlMapData.cs" "%~dp0DialogBranchForm.cs" "%~dp0SprawlFlyover.cs"
if errorlevel 1 (
    echo BUILD FAILED!
    exit /b 1
)
echo Built "%~dp0sprawl_flyover.exe" OK!
