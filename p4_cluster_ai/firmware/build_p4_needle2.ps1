$ErrorActionPreference = "Stop"
$env:IDF_PATH = "C:\esp\v6.1.1\esp-idf"
$env:IDF_TOOLS_PATH = "C:\Espressif"
$env:IDF_PYTHON_ENV_PATH = "C:\Espressif\tools\python\v6.1.1\venv"

# Dynamically add Espressif tool bin dirs (newest version first so esp-15.2.0 beats esp-14.2.0!)
$extra = @("$env:IDF_PYTHON_ENV_PATH\Scripts")
foreach ($tool in @("riscv32-esp-elf", "cmake", "ninja", "ccache")) {
    $base = Join-Path "$env:IDF_TOOLS_PATH\tools" $tool
    if (Test-Path $base) {
        Get-ChildItem $base -Directory | Sort-Object Name -Descending | ForEach-Object {
            $subBin = Get-ChildItem $_.FullName -Recurse -Directory -Filter "bin"
            foreach ($b in $subBin) { $extra += $b.FullName }
            $extra += $_.FullName
        }
    }
}
$env:PATH = ($extra -join ";") + ";" + $env:PATH

Set-Location "e:\papp_work\p4_needle2\p4_firmware"
$py = "$env:IDF_PYTHON_ENV_PATH\Scripts\python.exe"
if (-not (Test-Path build\build.ninja)) {
    cmake -G Ninja -DIDF_TARGET=esp32p4 -DPYTHON="$py" -DPYTHON_DEPS_CHECKED=1 -B build
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
ninja -C build
exit $LASTEXITCODE
