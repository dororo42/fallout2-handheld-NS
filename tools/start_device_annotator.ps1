<#
.SYNOPSIS
Launches the local Real-Device Screenshot Capture & Region-Annotation Studio.
#>
param(
    [int]$Port = 8765,
    [string]$AdbPath = "",
    [switch]$NoOpen
)

$ErrorActionPreference = "Stop"
$ScriptPath = Join-Path $PSScriptRoot "device_annotator.py"

$pyArgs = @("-B", $ScriptPath, "--port", "$Port")
if ($AdbPath) {
    $pyArgs += @("--adb", $AdbPath)
}
if ($NoOpen) {
    $pyArgs += "--no-open"
}

& python @pyArgs
