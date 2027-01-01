#Requires -Version 7.4
param([ValidateSet('x64', 'Win32')] [string]$Platform = 'x64')

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Set-Location "$PSScriptRoot/.."

msbuild src/MinimalImageViewer.vcxproj /p:Configuration=Release /p:Platform=$Platform `
    /p:IntDir=../out/$Platform/obj/ /p:OutDir=../out/$Platform/ /v:minimal
if ($Platform -eq 'Win32') { return }

$wil = ([xml](Get-Content src/packages.config -Raw)).packages.package
$include = "packages/$($wil.id).$($wil.version)/include"
$objects = Get-ChildItem out/x64/obj -Filter *.obj

# Tests that include implementation files must omit their compiled counterparts.
$suites = [ordered]@{
    stb_decoder = $null
    animation_blend = $null
    hdr_decode = $null
    operation_limits = @('image_io')
    background_failures = @('image_io', 'image_edit')
    file_actions = @('ui_actions', 'image_io')
    folder_browsing = @()
    navigation_memory = @()
    image_io_jobs = @()
}

foreach ($name in $suites.Keys) {
    Write-Host "Running $name"
    $test = "out/x64/${name}_tests"
    $exclude = $suites[$name]
    $libs = @()
    if ($null -ne $exclude) {
        $libs = ($objects | Where-Object { $_.BaseName -notin $exclude }).FullName
        $libs += 'comctl32.lib'
    }
    cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /Isrc /I $include "tests/${name}_tests.cpp" `
        "/Fo$test.obj" "/Fe$test.exe" @libs /link /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE
    & "./$test.exe"
}

# The GPU harness generates instrumented copies of two viewer sources.
python tests/gpu_recovery_tests.py x64 out/x64/obj
