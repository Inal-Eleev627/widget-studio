[CmdletBinding()]
param(
    [string]$Reports = (Join-Path $PSScriptRoot 'results'),
    [string]$Before,
    [string]$After
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'reports.ps1')

function Select-BenchmarkBuild([string]$Id, $Fallback) {
    if (!$Id) { return $Fallback }
    $matches = @($builds | Where-Object { (Get-ReportKey $_).StartsWith($Id) -or $_.commit.StartsWith($Id) })
    if ($matches.Count -ne 1) { throw "Expected one build matching $Id" }
    return $matches[0]
}
function Get-TimingIndex($Report) {
    $index = [ordered]@{}
    foreach ($row in @($Report.standard) + @($Report.ui)) {
        if ($row.unit -eq 'us') { $index[$row.metric] = $row }
    }
    return $index
}

$builds = @(Read-BenchmarkReports $Reports)
if ($builds.Count -lt 2) { throw 'At least two reports are needed for a comparison.' }
$old = Get-TimingIndex (Select-BenchmarkBuild $Before $builds[-2])
$new = Get-TimingIndex (Select-BenchmarkBuild $After $builds[-1])
foreach ($metric in $new.Keys) {
    $left = $old[$metric]
    $right = $new[$metric]
    if (!$left) { continue }
    [pscustomobject]@{
        Metric = $metric
        Runs = if ($right.runs) { $right.runs.Count } else { 1 }
        Before_us = $left.median
        After_us = $right.median
        Before_p95_us = $left.p95
        After_p95_us = $right.p95
        Speedup = if ($right.median -gt 0) { [math]::Round($left.median / $right.median, 2) }
    }
}
