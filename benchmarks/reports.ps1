# Shared by the runner, offline viewer and command-line comparison.
function Get-ReportKey($Report) {
    if ($Report.version -isnot [string] -or $Report.version -cnotmatch '^[0-9]+\.[0-9]+\.[0-9]+\z' -or
        $Report.commit -isnot [string] -or $Report.commit -cnotmatch '^([0-9a-f]{40}|[0-9a-f]{64})\z') {
        throw 'Invalid build identity'
    }
    return "$($Report.version)-$($Report.commit)"
}

function Assert-Measurement($Value, [string]$Name) {
    if ($Value -isnot [int] -and $Value -isnot [long] -and $Value -isnot [double] -or
        $Value -lt 0 -or [double]::IsInfinity($Value) -or [double]::IsNaN($Value)) {
        throw "Invalid measurement for $Name"
    }
}

function Assert-BenchmarkReport($Report) {
    $key = Get-ReportKey $Report
    if ($Report.schemaVersion -ne 1 -or !$Report.measuredAt -or !($Report.measuredAt -as [datetime]) -or
        !($Report.version -as [version]) -or
        !($Report.standard -or $Report.ui -or $Report.stress)) { throw "Invalid report for $key" }
    if ($Report.idle) {
        Assert-Measurement $Report.idle.duration_ms 'idle duration'
        Assert-Measurement $Report.idle.cpu_ms 'idle CPU'
        if ($Report.idle.duration_ms -eq 0) { throw 'Expected a positive idle duration' }
    }
    foreach ($section in 'standard', 'ui', 'stress') {
        if ($null -ne $Report.$section -and $Report.$section -isnot [array]) { throw "Invalid $section list" }
        $seen = @{}
        foreach ($row in $Report.$section) {
            if ($row.metric -cnotmatch '^[a-z][a-z0-9_]*$' -or $seen.ContainsKey($row.metric) -or
                $row.unit -notin 'us','count' -or !($row.samples -gt 0)) { throw "Invalid $section metric in $key" }
            $seen[$row.metric] = $true
            if ($null -ne $row.runs -and ($row.runs -isnot [array] -or $row.runs.Count -ne $row.samples)) {
                throw "Incomplete runs for $($row.metric)"
            }
            foreach ($sample in @($row) + $row.runs) {
                if ($null -eq $sample) { continue }
                Assert-Measurement $sample.median $row.metric
                Assert-Measurement $sample.p95 $row.metric
            }
        }
    }
}

function Write-BenchmarkFile([string]$Path, [string]$Content) {
    $Path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    $directory = [IO.Path]::GetDirectoryName($Path)
    [void][IO.Directory]::CreateDirectory($directory)
    $temp = Join-Path $directory ([guid]::NewGuid().ToString('N') + '.tmp')
    try {
        [IO.File]::WriteAllText($temp, $Content, [Text.UTF8Encoding]::new($false))
        if ([IO.File]::Exists($Path)) { [IO.File]::Replace($temp, $Path, [System.Management.Automation.Language.NullString]::Value) }
        else { [IO.File]::Move($temp, $Path) }
    } finally {
        if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
    }
}

function Save-BenchmarkReport($Report, [string]$Reports) {
    Assert-BenchmarkReport $Report
    $path = Join-Path $Reports ((Get-ReportKey $Report) + '.json')
    $json = ConvertTo-Json -InputObject $Report -Depth 10
    Write-BenchmarkFile $path ($json + [Environment]::NewLine)
}

function Read-BenchmarkReports([string]$Reports) {
    $entries = foreach ($file in Get-ChildItem -LiteralPath $Reports -File -Filter '*.json') {
        try {
            $entry = Get-Content -LiteralPath $file.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
            Assert-BenchmarkReport $entry
            if ((Get-ReportKey $entry) -cne $file.BaseName) { throw 'Filename and build identity disagree' }
            $entry
        } catch { Write-Warning "Skipping $($file.Name). $_" }
    }
    $entries | Sort-Object { [datetime]$_.measuredAt }, { [version]$_.version }, commit
}

function Get-WidgetMedian([double[]]$Values) {
    $sorted = @($Values | Sort-Object)
    $middle = [int][math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2) { return $sorted[$middle] }
    return ($sorted[$middle - 1] + $sorted[$middle]) / 2
}

function Get-PairedTimings($Rows, [int]$Runs) {
    foreach ($group in $Rows | Where-Object unit -eq 'us' | Group-Object metric) {
        $sample = $group.Group
        if ($sample.Count -ne $Runs) { throw "Incomplete UI runs for $($group.Name)" }
        [pscustomobject]@{
            metric = $group.Name
            unit = 'us'
            samples = $Runs
            median = Get-WidgetMedian $sample.median
            p95 = Get-WidgetMedian $sample.p95
            runs = @($sample | Select-Object median, p95)
        }
    }
}

function Invoke-NativeReport([string]$Executable, [string[]]$Options) {
    # A pipeline makes PowerShell wait for the GUI-subsystem idle probe and capture its stdout.
    $output = & $Executable @Options | Out-String
    if ($LASTEXITCODE) { throw "Benchmark failed ($LASTEXITCODE) in $Executable" }
    $report = $output | ConvertFrom-Json
    if (!$report) { throw "No report from $Executable" }
    return $report
}
