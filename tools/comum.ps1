# Shared settings for the scripts in this folder.
$ErrorActionPreference = "Stop"

$ProjectRoot = Split-Path -Parent $PSScriptRoot
# Folder holding xpack-openocd-0.12.0-7 and xpack-arm-none-eabi-gcc-15.2.1-1.1.
# Set XDL_TOOLS_ROOT to use another location.
$ToolsRoot = if ($env:XDL_TOOLS_ROOT) { $env:XDL_TOOLS_ROOT } else { "C:\tools\embedded" }
$OpenOcd = Join-Path $ToolsRoot "xpack-openocd-0.12.0-7\bin\openocd.exe"

if (-not (Test-Path $OpenOcd)) {
    Write-Host "OpenOCD nao encontrado em $OpenOcd" -ForegroundColor Red
    exit 1
}
