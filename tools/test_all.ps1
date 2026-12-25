$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location -Path $root

# Activate portable MSVC
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $act = Join-Path $root "..\LightPDF\tools\msvc\activate.ps1"
    if (-not (Test-Path $act)) { $act = Join-Path $root "tools\msvc\activate.ps1" }
    if (-not (Test-Path $act)) { Write-Error "Portable MSVC not found!" }
    . $act
}

New-Item -ItemType Directory -Path "bin\obj_test" -Force | Out-Null

Write-Host "Compiling headless unit tests..." -ForegroundColor Cyan
$flags = @(
    "/nologo", "/std:c++20", "/W4", "/EHsc", "/permissive-", "/utf-8",
    "/DNOMINMAX", "/DUNICODE", "/D_UNICODE", "/DWIN32_LEAN_AND_MEAN",
    "/O2", "/MT", "/I", "src", "/Fo`"bin\obj_test/`""
)
$sources = @(
    "tests\unit_tests.cpp",
    "src\canvas.cpp",
    "src\history.cpp",
    "src\tools.cpp",
    "src\image_io.cpp",
    "src\settings.cpp",
    "src\cursors.cpp",
    "src\tab_manager.cpp"
)
$libs = @(
    "user32.lib", "kernel32.lib", "gdi32.lib", "shell32.lib", "ole32.lib", "oleaut32.lib",
    "windowscodecs.lib", "d2d1.lib", "dwrite.lib", "uuid.lib"
)
& cl.exe @flags @sources /Fe"bin\unit_tests.exe" /link @libs
if ($LASTEXITCODE -ne 0) {
    Write-Error "Unit test compilation failed!"
}

Write-Host "Running bin\unit_tests.exe..." -ForegroundColor Cyan
& .\bin\unit_tests.exe
$exitCode = $LASTEXITCODE
if ($exitCode -ne 0) {
    $hex = ("0x{0:X8}" -f ($exitCode -band 0xFFFFFFFF))
    Write-Error ("unit_tests.exe exited with code {0} ({1})" -f $exitCode, $hex)
    exit $exitCode
}
exit 0
