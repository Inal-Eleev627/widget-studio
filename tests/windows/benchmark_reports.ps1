$ErrorActionPreference = 'Stop'
$tools = Join-Path $PSScriptRoot '..\..\benchmarks'
. (Join-Path $tools 'reports.ps1')

function Assert-Result($ok, [string]$message) {
    if (!$ok) { throw $message }
}
function New-TestReport($version, $commit, $duration) {
    [pscustomobject]@{
        schemaVersion = 1
        version = $version
        commit = $commit
        measuredAt = '2026-12-25'
        standard = @(
            [pscustomobject]@{metric='discover'; unit='us'; samples=5; median=$duration; p95=13.25}
            [pscustomobject]@{metric='warp'; unit='count'; samples=1; median=0; p95=0}
        )
    }
}
$dir = Join-Path ([IO.Path]::GetTempPath()) ('WidgetReports-' + [guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($dir)
try {
    $id = 'a' * 40
    $first = New-TestReport '0.7.0' $id 10.5
    $other = New-TestReport '0.7.0' (('a' * 39) + 'b') 4.25
    $release = New-TestReport '0.7.1' $id 2.5
    $first | Add-Member idle ([pscustomobject]@{duration_ms=60000; cpu_ms=0; graphics='hardware'})
    foreach ($report in $first, $other, $release) { Save-BenchmarkReport $report $dir }
    $path = Join-Path $dir "0.7.0-$id.json"
    Assert-Result ((Get-Content $path -Raw | ConvertFrom-Json).idle.cpu_ms -eq 0) 'Measured zero lost'
    $first = New-TestReport '0.7.0' $id 8.5
    Save-BenchmarkReport $first $dir
    $saved = Get-Content $path -Raw | ConvertFrom-Json
    Assert-Result ($saved.standard[0].median -eq 8.5 -and !$saved.idle) 'Expected full replacement'
    Assert-Result (@(Get-ChildItem $dir).Count -eq 3) 'Expected three distinct keys without temporary files'
    $invalid = New-TestReport '0.7.0' $id 'invalid'
    $wrongTime = New-TestReport '0.7.0' $id 1
    $wrongTime.measuredAt = 'invalid'
    $wrongIdle = New-TestReport '0.7.0' $id 1
    $wrongIdle | Add-Member idle ([pscustomobject]@{ duration_ms = -1 })
    foreach ($bad in @($invalid, $wrongTime, $wrongIdle, (New-TestReport '../bad' $id 1),
                         (New-TestReport '0.7.0' 'incomplete' 1))) {
        $rejected = $false
        try { Save-BenchmarkReport $bad $dir } catch { $rejected = $true }
        Assert-Result $rejected 'Invalid report accepted'
    }
    Assert-Result ((Get-Content $path -Raw | ConvertFrom-Json).standard[0].median -eq 8.5) 'Bad data replaced a good report'
    $comparison = @(& (Join-Path $tools 'summarize.ps1') -Reports $dir -Before "0.7.0-$id" -After "0.7.0-$($other.commit)")
    Assert-Result ($comparison.Count -eq 1 -and $comparison[0].Speedup -eq 2) 'Expected matching timings only'
    $rows = foreach ($time in 2.5, 1, 4, 3) {
        [pscustomobject]@{metric='select_all'; unit='us'; samples=31; median=$time; p95=($time+1)}
    }
    $group = @(Get-PairedTimings $rows 4)
    Assert-Result ($group[0].median -eq 2.75 -and $group[0].p95 -eq 3.75 -and $group[0].runs.Count -eq 4) 'UI aggregation'
    $rejected = $false
    try { Get-PairedTimings $rows 5 } catch { $rejected = $true }
    Assert-Result $rejected 'Incomplete UI data accepted'
    $other | Add-Member note '</script><script>unexpected()</script>'
    Save-BenchmarkReport $other $dir
    $release | Add-Member ui $group
    Save-BenchmarkReport $release $dir
    Set-Content -LiteralPath (Join-Path $dir 'broken.json') -Value '{' -Encoding UTF8
    & (Join-Path $tools 'view.ps1') -Reports $dir -WarningAction SilentlyContinue
    $page = Get-Content (Join-Path $dir 'index.html') -Raw -Encoding UTF8
    Assert-Result ($page.Contains($id) -and !$page.Contains('<script>unexpected()') -and !$page.Contains('https://')) 'Unsafe or missing offline data'
    $payload = [regex]::Match($page, '<script id="data" type="application/json">(.*?)</script>').Groups[1].Value
    $entries = $payload | ConvertFrom-Json
    Assert-Result ($entries.Count -eq 3 -and $entries[-1].ui[0].runs.Count -eq 4) 'Viewer lost a build or paired measurements'
    'Report tests passed'
} finally {
    # Delete only the fixture created by this test, leaving any unexpected subdirectories intact.
    Get-ChildItem -LiteralPath $dir -File | Remove-Item -Force
    Remove-Item -LiteralPath $dir
}
