[CmdletBinding()]
param([string]$Reports = (Join-Path $PSScriptRoot 'results'), [switch]$Open)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'reports.ps1')

$reportsPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Reports)
$builds = @(Read-BenchmarkReports $reportsPath)
if (!$builds.Count) { throw 'No saved reports. Run benchmarks/run.ps1 first.' }
$payload = (ConvertTo-Json -InputObject $builds -Depth 12 -Compress).Replace('<', '\u003c')
$template = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot 'viewer.html')
$marker = '<script id="data" type="application/json">[]</script>'
if (!$template.Contains($marker)) { throw 'Missing viewer data placeholder' }
$page = $template.Replace($marker, $marker.Replace('[]', $payload))
$path = Join-Path $reportsPath 'index.html'
Write-BenchmarkFile $path $page
Write-Output "Chart viewer at $path"
if ($Open) { Start-Process -FilePath $path }
