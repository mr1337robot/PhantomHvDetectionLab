param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [ValidateSet("All", "User", "Kernel")]
    [string]$Target = "All"
)

$ErrorActionPreference = "Stop"
$solution = Join-Path $PSScriptRoot "PhantomHvDetectionLab.sln"
$userProject = Join-Path $PSScriptRoot "user\PhantomHvDetectionLab-user.vcxproj"
$kernelProject = Join-Path $PSScriptRoot "kernel\PhantomHvDetectionLab-probe.vcxproj"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = $null
if (Test-Path $vswhere) {
    $msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe | Select-Object -First 1
}
if (-not $msbuild) {
    $msbuild = "MSBuild.exe"
}

switch ($Target) {
    "User" { $buildTarget = $userProject }
    "Kernel" { $buildTarget = $kernelProject }
    default { $buildTarget = $solution }
}

& $msbuild $buildTarget /t:Rebuild /p:Configuration=$Configuration /p:Platform=x64 /m /v:minimal
if ($LASTEXITCODE -ne 0) {
    throw "PhantomHvDetectionLab build failed"
}

if ($Target -eq "All" -or $Target -eq "User") {
    Write-Host "PhantomHvDetectionLab user:   $PSScriptRoot\build\bin\$Configuration\PhantomHvDetectionLab.exe"
}
if ($Target -eq "All" -or $Target -eq "Kernel") {
    Write-Host "PhantomHvDetectionLab probe:  $PSScriptRoot\build\bin\$Configuration\PhantomHvDetectionLabProbe.sys"
}
