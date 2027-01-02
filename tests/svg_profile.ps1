# Run from a VS x64 developer PowerShell after building the Release objects with scripts/ci.ps1.
param([ValidateSet('hardware', 'warp')] [string[]]$Drivers = @('hardware', 'warp'))
$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot/.."
$wil = ([xml](Get-Content src/packages.config -Raw)).packages.package
$include = "packages/$($wil.id).$($wil.version)/include"
$objects = (Get-ChildItem out/x64/obj -Filter *.obj | Where-Object BaseName -ne image_io).FullName
$exe = 'out/x64/svg_profile.exe'
cl /nologo /std:c++20 /EHsc /O2 /MT /utf-8 /Isrc /I $include tests/svg_profile.cpp `
    /Foout/x64/svg_profile.obj "/Fe$exe" @objects comctl32.lib /link /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:CONSOLE
if ($LASTEXITCODE) { throw 'Profile build failed' }

$cases = 'trace 1000','trace 32000','points 32000','id 260000','line 4096','shortdash 4096',
    'curve 1024','curve 4096','dash 256','dash 1024','dash 4096'
$csv = 'out/x64/svg_profile.csv'
'driver,kind,count,bytes,validate_ms,create_ms,submit_ms,first_ms,zoom_ms,peak_MiB' | Set-Content $csv
foreach ($driver in $Drivers) {
    foreach ($case in $cases) {
        foreach ($trial in 1..3) {
            $process = [System.Diagnostics.Process]::new()
            try {
                $process.StartInfo.FileName = (Resolve-Path $exe).Path
                $process.StartInfo.Arguments = "$case $driver"
                $process.StartInfo.UseShellExecute = $false
                $process.StartInfo.CreateNoWindow = $true
                $process.StartInfo.RedirectStandardOutput = $true
                $null = $process.Start()
                if (!$process.WaitForExit(15000)) {
                    $process.Kill()
                    throw "Timed out on $driver $case"
                }
                if ($process.ExitCode) { throw "Failed on $driver $case" }
                $row = $process.StandardOutput.ReadToEnd().Trim()
                Add-Content $csv $row
                Write-Host $row
            } finally { $process.Dispose() }
        }
    }
}
