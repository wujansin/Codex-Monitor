[CmdletBinding()]
param(
    [string]$ArduinoCli = 'arduino-cli',
    [string]$CompilerPath,
    [string]$LibrariesDirectory,
    [string]$BuildDirectory = (Join-Path $PSScriptRoot '..\build-firmware\quiet-oled'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\build-firmware\quiet-oled-compiled')
)
$ErrorActionPreference = 'Stop'
$sketch = (Resolve-Path (Join-Path $PSScriptRoot '..\Firmware\CodexMonitor')).Path
$properties = @('--build-property', 'compiler.cpp.extra_flags=-includequiet_usb_leds.h')
if ($CompilerPath) { $properties += @('--build-property', "compiler.path=$CompilerPath") }
if ($LibrariesDirectory) { $properties += @('--libraries', $LibrariesDirectory) }
$previousIncludePath = $env:CPLUS_INCLUDE_PATH
try {
    $env:CPLUS_INCLUDE_PATH = if ($previousIncludePath) { "$sketch;$previousIncludePath" } else { $sketch }
    & $ArduinoCli compile --clean --fqbn arduino:avr:micro --warnings all --build-path $BuildDirectory --output-dir $OutputDirectory @properties $sketch
    if ($LASTEXITCODE -ne 0) { throw "Arduino compile failed with exit code $LASTEXITCODE" }
} finally {
    $env:CPLUS_INCLUDE_PATH = $previousIncludePath
}
