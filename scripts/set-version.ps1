param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^\d+\.\d+\.\d+$')]
    [string]$Version
)

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$versionParts = $Version.Split('.')
$numericVersion = "$Version.0"
$resourceVersion = ($versionParts + '0') -join ', '

$resourcePath = Join-Path $repoRoot 'src\Resource.rc'
$resource = [System.IO.File]::ReadAllText($resourcePath)
$resource = [regex]::Replace($resource, '(?m)^FILEVERSION\s+\d+,\s*\d+,\s*\d+,\s*\d+(?=\r?$)', "FILEVERSION $resourceVersion")
$resource = [regex]::Replace($resource, '(?m)^PRODUCTVERSION\s+\d+,\s*\d+,\s*\d+,\s*\d+(?=\r?$)', "PRODUCTVERSION $resourceVersion")
$resource = [regex]::Replace($resource, '(?m)^(VALUE "(?:FileVersion|ProductVersion)", ")\d+\.\d+\.\d+\.\d+("\s*)$', "`${1}$numericVersion`${2}")
[System.IO.File]::WriteAllText($resourcePath, $resource)

$manifestPath = Join-Path $repoRoot 'windowsstore\Package.appxmanifest'
$manifest = [System.IO.File]::ReadAllText($manifestPath)
$manifest = [regex]::Replace($manifest, '(?m)^(\s*Version=")\d+\.\d+\.\d+\.\d+("\s*/>)', "`${1}$numericVersion`${2}")
[System.IO.File]::WriteAllText($manifestPath, $manifest)

Write-Output "Updated resource and Store package versions to $numericVersion. Set src/version.h to L`"$Version`" for the app title."
