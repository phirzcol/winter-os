@echo off
setlocal
set CSC=C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe
if not exist "%CSC%" set CSC=C:\Windows\Microsoft.NET\Framework\v4.0.30319\csc.exe
set SUITE=E:\papp_work\winter_os\launcher\apps\sprawl_isle\pc_flyover
echo Building WinterVncElvServer.exe (Standalone ELV1-Live + RFB 3.8 VNC + Mono Audio + Web Server)...
"%CSC%" /nologo /target:winexe /optimize+ /unsafe /platform:x64 /out:"%~dp0WinterVncElvServer.exe" ^
  /r:System.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.ServiceProcess.dll ^
  "%SUITE%\Elv1LiveEncoder.cs" "%SUITE%\WasapiMonoStreamer.cs" ^
  "%~dp0ServerConfig.cs" "%~dp0RfbVncServer.cs" "%~dp0ElvWebServer.cs" "%~dp0MainServerForm.cs"
if errorlevel 1 (
    echo BUILD FAILED!
    exit /b 1
)
echo Built "%~dp0WinterVncElvServer.exe" OK!
