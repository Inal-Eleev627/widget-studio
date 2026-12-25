[CmdletBinding()]
param([switch]$CompareBaseline, [switch]$Stress, [switch]$Idle)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$reports = Join-Path $root 'out\benchmarks'
New-Item -ItemType Directory -Force -Path $reports | Out-Null

function Invoke-WidgetBenchmark([string]$Source, [string]$Label) {
    Push-Location -LiteralPath $Source
    try {
        cmake --preset windows-x64
        if ($LASTEXITCODE) { throw 'CMake configuration failed' }
        cmake --build --preset release --target studio_bench WidgetRuntime
        if ($LASTEXITCODE) { throw 'Release build failed' }
        $bin = Join-Path $Source 'out\windows-x64\bin\Release'
        $runner = Join-Path $bin 'studio_bench.exe'
        & $runner | Tee-Object -FilePath (Join-Path $reports "$Label.csv")
        if ($LASTEXITCODE) { throw "Benchmark failed for $Label" }
        if ($Stress -and $Label -eq 'current') {
            & $runner --stress | Tee-Object -FilePath (Join-Path $reports 'stress.csv')
            if ($LASTEXITCODE) { throw 'Large collection benchmark failed' }
        }
        if ($Idle) {
            & (Join-Path $bin 'WidgetRuntime.exe') --idle-test | Tee-Object -FilePath (Join-Path $reports "$Label-idle.json")
            if ($LASTEXITCODE) { throw "Idle test failed for $Label" }
        }
    } finally { Pop-Location }
}

if ($CompareBaseline) {
    # Use a fresh archive so the comparison never changes the working tree or checks out a different branch.
    $revision = '14ac4c7711a950537420a9d8c58ca2a35e95539c'
    $source = Join-Path $reports ('base-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
    if (Test-Path -LiteralPath $source) { throw 'Expected a fresh build directory' }
    $archive = "$source.zip"
    git -C $root archive --format=zip -o $archive $revision
    if ($LASTEXITCODE) { throw 'Baseline commit unavailable. Use a clone with full history.' }
    Expand-Archive -LiteralPath $archive -DestinationPath $source
    Copy-Item -LiteralPath $PSScriptRoot -Destination (Join-Path $source 'benchmarks') -Recurse
    Add-Content -LiteralPath (Join-Path $source 'CMakeLists.txt') -Value @('', 'add_subdirectory(benchmarks)') -Encoding ASCII
    Invoke-WidgetBenchmark $source 'baseline'
}
Invoke-WidgetBenchmark $root 'current'
if ($CompareBaseline) {
    & (Join-Path $PSScriptRoot 'compare-ui.ps1') -Baseline $source
    $comparison = & (Join-Path $PSScriptRoot 'summarize.ps1')
    $csvOptions = @{}
    if ($PSVersionTable.PSVersion.Major -lt 6) { $csvOptions.NoTypeInformation = $true }
    $comparison | Export-Csv (Join-Path $reports 'comparison.csv') -Encoding UTF8 @csvOptions
    $comparison | Format-Table -AutoSize
}
Write-Output "Reports in $reports"
