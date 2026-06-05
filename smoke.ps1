param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [string]$Phase = "dev-smoke",

    [int]$Samples = 20,

    [int]$Warmup = 2,

    [switch]$Build
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$buildScript = Join-Path $PSScriptRoot "build.ps1"
$exe = Join-Path $PSScriptRoot "build\bin\$Configuration\PhantomHvDetectionLab.exe"
$outDir = Join-Path $root "build"

if ($Build -or !(Test-Path $exe)) {
    & $buildScript -Configuration $Configuration -Target All
}

if (!(Test-Path $outDir)) {
    New-Item -Path $outDir -ItemType Directory | Out-Null
}

$json = Join-Path $outDir "phantom-hv-detection-lab-local-smoke.json"
$csv = Join-Path $outDir "phantom-hv-detection-lab-local-smoke.csv"
$kernelJson = Join-Path $outDir "phantom-hv-detection-lab-kernel-client-smoke.json"
$kernelCsv = Join-Path $outDir "phantom-hv-detection-lab-kernel-client-smoke.csv"

& $exe --phase $Phase --samples $Samples --warmup $Warmup --json $json --csv $csv
if ($LASTEXITCODE -ne 0) {
    throw "PhantomHvDetectionLab user-mode smoke failed"
}

& $exe --phase "$Phase-kernel-client" --samples 5 --warmup 1 --kernel-probe --json $kernelJson --csv $kernelCsv
if ($LASTEXITCODE -ne 0) {
    throw "PhantomHvDetectionLab kernel-client smoke failed"
}

Write-Host "PhantomHvDetectionLab smoke artifacts:"
Write-Host "  $json"
Write-Host "  $csv"
Write-Host "  $kernelJson"
Write-Host "  $kernelCsv"
