[CmdletBinding()]
param(
    [switch]$CompareBaseline,
    [switch]$Stress,
    [switch]$Idle,
    [string]$Reports = (Join-Path $PSScriptRoot 'results'),
    [switch]$Open
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'reports.ps1')
$root = Split-Path -Parent $PSScriptRoot
$Reports = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Reports)

function Invoke-WidgetBenchmark([string]$Source, [string]$Revision, [switch]$Archive) {
    Push-Location -LiteralPath $Source
    try {
        $options = if ($Archive) { "-DSTUDIO_BENCH_REVISION=$Revision" } else { '-USTUDIO_BENCH_REVISION' }
        cmake --preset windows-x64 $options | Out-Host
        if ($LASTEXITCODE) { throw 'CMake configuration failed' }
        cmake --build --preset release --target studio_bench WidgetRuntime | Out-Host
        if ($LASTEXITCODE) { throw 'Release build failed' }
        $bin = Join-Path $Source 'out\windows-x64\bin\Release'
        $runner = Join-Path $bin 'studio_bench.exe'
        $entry = Invoke-NativeReport $runner @('--stdout')
        Assert-BenchmarkReport $entry
        if (!$entry.standard -or $entry.commit -cne $Revision) { throw 'Unexpected benchmark build' }
        if ($Stress -and !$Archive) {
            $large = Invoke-NativeReport $runner @('--stdout', '--stress')
            if (!$large.stress -or (Get-ReportKey $large) -ne (Get-ReportKey $entry)) { throw 'Unexpected stress build' }
            $entry | Add-Member stress $large.stress
        }
        if ($Idle) {
            $idleData = Invoke-NativeReport (Join-Path $bin 'WidgetRuntime.exe') @('--idle-test')
            if (!$idleData.duration_ms) { throw 'Missing idle measurements' }
            $entry | Add-Member idle $idleData
        }
        return $entry
    } finally { Pop-Location }
}

$head = git -C $root rev-parse --verify HEAD
if ($LASTEXITCODE) { throw 'Run this script in a Git checkout.' }
if ($CompareBaseline) {
    # Use a fresh archive so the comparison never changes the working tree or checks out a different branch.
    $revision = '14ac4c7711a950537420a9d8c58ca2a35e95539c'
    $buildRoot = Join-Path $root 'out\benchmarks'
    [void][IO.Directory]::CreateDirectory($buildRoot)
    $source = Join-Path $buildRoot ('base-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
    if (Test-Path -LiteralPath $source) { throw 'Expected a fresh build directory' }
    $archive = "$source.zip"
    git -C $root archive --format=zip -o $archive $revision
    if ($LASTEXITCODE) { throw 'Baseline commit unavailable. Use a clone with full history.' }
    Expand-Archive -LiteralPath $archive -DestinationPath $source
    $harness = Join-Path $source 'benchmarks'
    [void][IO.Directory]::CreateDirectory($harness)
    Get-ChildItem -LiteralPath $PSScriptRoot -File | Copy-Item -Destination $harness
    Add-Content -LiteralPath (Join-Path $source 'CMakeLists.txt') -Value @('', 'add_subdirectory(benchmarks)') -Encoding ASCII
    $baseline = Invoke-WidgetBenchmark $source $revision -Archive
}
$current = Invoke-WidgetBenchmark $root $head
if ($CompareBaseline) {
    $paired = & (Join-Path $PSScriptRoot 'compare-ui.ps1') -Baseline $source -Collect
    foreach ($label in 'baseline','current') {
        $report = if ($label -eq 'baseline') { $baseline } else { $current }
        if ((Get-ReportKey $report) -ne (Get-ReportKey $paired[$label])) { throw 'Unexpected paired build' }
        $report | Add-Member ui $paired[$label].ui
        Assert-BenchmarkReport $report
    }
    Save-BenchmarkReport $baseline $Reports
}
Save-BenchmarkReport $current $Reports
if ($CompareBaseline) {
    & (Join-Path $PSScriptRoot 'summarize.ps1') -Reports $Reports -Before (Get-ReportKey $baseline) -After (Get-ReportKey $current) | Format-Table -AutoSize
}
Write-Output "Reports in $Reports"
& (Join-Path $PSScriptRoot 'view.ps1') -Reports $Reports -Open:$Open
