@echo off
cd /d E:\papp_work\winter_p4_launcher
python papp-sdk/tools/papp_build.py --name cinderhorn --src community/cinderhorn1/main.c community/cinderhorn1/rpg.c e3d_include/e3d.c e3d_include/e3d_render.c e3d_include/e3d_simd_espv.c e3d_include/e3d_simd_pie.c --inc e3d_include --libc
exit /b %ERRORLEVEL%
