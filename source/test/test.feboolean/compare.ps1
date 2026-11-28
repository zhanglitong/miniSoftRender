# Differential test comparer (Windows PowerShell 5.1 compatible).
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File compare.ps1 -Ported <exe> -Reference <exe> [-Tol 1e-9] [-Skip "case1,case2"]
# Parses RESULT| / EXTRA| lines from both executables' stdout:
#   - integer keys (nv/ne/nt/genus/status/empty and integer-valued EXTRA) must match exactly;
#   - float keys allow absolute/relative tolerance Tol;
#   - inf/-inf/nan are compared as the same non-finite kind.
param(
    [Parameter(Mandatory = $true)][string]$Ported,
    [Parameter(Mandatory = $true)][string]$Reference,
    [double]$Tol = 0.000000001,
    [string]$Skip = ""
)

$ErrorActionPreference = 'Stop'
$inv = [Globalization.CultureInfo]::InvariantCulture
$intKeys = @{ nv = $true; ne = $true; nt = $true; genus = $true; status = $true; empty = $true }
$parseErrors = New-Object System.Collections.ArrayList

function Format-Num([double]$v)
{
    if ([double]::IsNaN($v)) { return 'nan' }
    if ([double]::IsPositiveInfinity($v)) { return 'inf' }
    if ([double]::IsNegativeInfinity($v)) { return '-inf' }
    return $v.ToString('G17', $inv)
}

function ConvertTo-Num([string]$s)
{
    $t = $s.Trim()
    $l = $t.ToLowerInvariant()
    if ($l -eq 'inf' -or $l -eq '+inf' -or $l -eq 'infinity' -or $l -eq '+infinity') { return [double]::PositiveInfinity }
    if ($l -eq '-inf' -or $l -eq '-infinity') { return [double]::NegativeInfinity }
    if ($l -eq 'nan' -or $l -eq '+nan' -or $l -eq '-nan') { return [double]::NaN }
    return [double]::Parse($t, [Globalization.NumberStyles]::Float, $inv)
}

# Returns $null on success, otherwise a failure description string.
function Compare-One([string]$caseName, [string]$key, [string]$ps, [string]$rs, [bool]$asInt)
{
    if ($asInt)
    {
        $pv = [long]0
        $rv = [long]0
        if (-not [long]::TryParse($ps.Trim(), [Globalization.NumberStyles]::Integer, $inv, [ref]$pv))
        {
            return "[FAIL] $caseName.$key ported=$ps reference=$rs (unparsable integer)"
        }
        if (-not [long]::TryParse($rs.Trim(), [Globalization.NumberStyles]::Integer, $inv, [ref]$rv))
        {
            return "[FAIL] $caseName.$key ported=$ps reference=$rs (unparsable integer)"
        }
        if ($pv -ne $rv)
        {
            return "[FAIL] $caseName.$key ported=$pv reference=$rv diff=$($pv - $rv)"
        }
        return $null
    }

    try
    {
        $pd = ConvertTo-Num $ps
        $rd = ConvertTo-Num $rs
    }
    catch
    {
        return "[FAIL] $caseName.$key ported=$ps reference=$rs (unparsable number)"
    }

    $pNan = [double]::IsNaN($pd)
    $rNan = [double]::IsNaN($rd)
    if ($pNan -or $rNan)
    {
        if ($pNan -and $rNan) { return $null }
        return "[FAIL] $caseName.$key ported=$(Format-Num $pd) reference=$(Format-Num $rd) diff=nan"
    }

    $pInf = [double]::IsInfinity($pd)
    $rInf = [double]::IsInfinity($rd)
    if ($pInf -or $rInf)
    {
        if ($pd -eq $rd) { return $null }
        return "[FAIL] $caseName.$key ported=$(Format-Num $pd) reference=$(Format-Num $rd) diff=inf"
    }

    $diff  = [math]::Abs($pd - $rd)
    $scale = [math]::Max(1.0, [math]::Max([math]::Abs($pd), [math]::Abs($rd)))
    if ($diff -le ($Tol * $scale)) { return $null }
    return "[FAIL] $caseName.$key ported=$(Format-Num $pd) reference=$(Format-Num $rd) diff=$(Format-Num $diff)"
}

function Parse-Lines($lines)
{
    $result = @{}
    $extra  = @{}
    foreach ($rawLine in $lines)
    {
        if ($null -eq $rawLine) { continue }
        $line = [string]$rawLine
        if ($line.StartsWith('RESULT|'))
        {
            $parts = $line.Split('|')
            if ($parts.Count -lt 3)
            {
                [void]$parseErrors.Add("[FAIL] malformed RESULT line: $line")
                continue
            }
            $name = $parts[1]
            if ($result.ContainsKey($name))
            {
                [void]$parseErrors.Add("[FAIL] duplicate RESULT case: $name")
                continue
            }
            $h = @{}
            for ($i = 2; $i -lt $parts.Count; $i++)
            {
                $kv = $parts[$i]
                $eq = $kv.IndexOf('=')
                if ($eq -le 0) { continue }
                $h[$kv.Substring(0, $eq)] = $kv.Substring($eq + 1)
            }
            $result[$name] = $h
        }
        elseif ($line.StartsWith('EXTRA|'))
        {
            $parts = $line.Split('|')
            if ($parts.Count -lt 3)
            {
                [void]$parseErrors.Add("[FAIL] malformed EXTRA line: $line")
                continue
            }
            $name = $parts[1]
            if (-not $extra.ContainsKey($name)) { $extra[$name] = @{} }
            for ($i = 2; $i -lt $parts.Count; $i++)
            {
                $kv = $parts[$i]
                $eq = $kv.IndexOf('=')
                if ($eq -le 0) { continue }
                $extra[$name][$kv.Substring(0, $eq)] = $kv.Substring($eq + 1)
            }
        }
    }
    return @{ result = $result; extra = $extra }
}

function Invoke-CaseExe([string]$exe, [string]$tag)
{
    if (-not (Test-Path -LiteralPath $exe))
    {
        Write-Host "[FAIL] $tag executable not found: $exe"
        exit 1
    }
    $errFile = [IO.Path]::GetTempFileName()
    $out = @()
    try
    {
        $out = & $exe 2> $errFile
        $code = $LASTEXITCODE
    }
    catch
    {
        Write-Host "[FAIL] $tag failed to start: $($_.Exception.Message)"
        if (Test-Path -LiteralPath $errFile) { Remove-Item -LiteralPath $errFile -Force }
        exit 1
    }
    $err = ''
    if (Test-Path -LiteralPath $errFile)
    {
        $err = [string](Get-Content -LiteralPath $errFile -Raw)
        Remove-Item -LiteralPath $errFile -Force
    }
    if ($code -ne 0)
    {
        Write-Host "[FAIL] $tag exited with code $code"
        if ($null -ne $err -and $err.Trim() -ne '') { Write-Host $err }
        exit 1
    }
    if ($null -ne $err -and $err.Trim() -ne '')
    {
        Write-Host "[WARN] $tag stderr: $($err.Trim())"
    }
    return $out
}

# ------------------------------------------------------------------ run
$portedLines = Invoke-CaseExe $Ported 'ported'
$refLines    = Invoke-CaseExe $Reference 'reference'

$portedData = Parse-Lines $portedLines
$refData    = Parse-Lines $refLines

$failures = New-Object System.Collections.ArrayList
foreach ($e in $parseErrors) { [void]$failures.Add([string]$e) }

$skipped = @{}
if ($Skip -ne '')
{
    foreach ($s in $Skip.Split(','))
    {
        $t = $s.Trim()
        if ($t -ne '') { $skipped[$t] = $true }
    }
}

$metricCount = 0
$caseCount   = 0

# ---- case names must match one-to-one
foreach ($n in @($portedData.result.Keys))
{
    if (-not $refData.result.ContainsKey($n)) { [void]$failures.Add("[FAIL] case=$n missing in reference") }
}
foreach ($n in @($refData.result.Keys))
{
    if (-not $portedData.result.ContainsKey($n)) { [void]$failures.Add("[FAIL] case=$n unexpected in reference (missing in ported)") }
}

# ---- EXTRA names must have a RESULT line on both sides
$extraNames = @{}
foreach ($n in @($portedData.extra.Keys)) { $extraNames[$n] = $true }
foreach ($n in @($refData.extra.Keys)) { $extraNames[$n] = $true }
foreach ($n in @($extraNames.Keys))
{
    if (-not $portedData.result.ContainsKey($n)) { [void]$failures.Add("[FAIL] $n EXTRA without ported RESULT") }
    if (-not $refData.result.ContainsKey($n)) { [void]$failures.Add("[FAIL] $n EXTRA without reference RESULT") }
}

# ---- compare RESULT keys
foreach ($n in @($portedData.result.Keys))
{
    if (-not $refData.result.ContainsKey($n)) { continue }
    if ($skipped.ContainsKey($n)) { Write-Host "[SKIP] $n"; continue }
    $caseCount++
    $ph = $portedData.result[$n]
    $rh = $refData.result[$n]

    foreach ($k in @($ph.Keys))
    {
        if (-not $rh.ContainsKey($k)) { [void]$failures.Add("[FAIL] $n.$k missing in reference"); continue }
        $metricCount++
        $isInt = [bool]$intKeys[$k]
        $why = Compare-One $n $k ([string]$ph[$k]) ([string]$rh[$k]) $isInt
        if ($null -ne $why) { [void]$failures.Add($why) }
    }
    foreach ($k in @($rh.Keys))
    {
        if (-not $ph.ContainsKey($k)) { [void]$failures.Add("[FAIL] $n.$k missing in ported"); continue }
    }
}

# ---- compare EXTRA keys
foreach ($n in @($extraNames.Keys))
{
    if ($skipped.ContainsKey($n)) { continue }
    if (-not $portedData.extra.ContainsKey($n)) { [void]$failures.Add("[FAIL] $n EXTRA missing in ported"); continue }
    if (-not $refData.extra.ContainsKey($n)) { [void]$failures.Add("[FAIL] $n EXTRA missing in reference"); continue }
    $ph = $portedData.extra[$n]
    $rh = $refData.extra[$n]

    foreach ($k in @($ph.Keys))
    {
        if (-not $rh.ContainsKey($k)) { [void]$failures.Add("[FAIL] $n.$k missing in reference"); continue }
        $metricCount++
        $isInt = ([string]$ph[$k]).Trim() -match '^-?\d+$'
        $why = Compare-One $n $k ([string]$ph[$k]) ([string]$rh[$k]) $isInt
        if ($null -ne $why) { [void]$failures.Add($why) }
    }
    foreach ($k in @($rh.Keys))
    {
        if (-not $ph.ContainsKey($k)) { [void]$failures.Add("[FAIL] $n.$k missing in ported"); continue }
    }
}

# ------------------------------------------------------------------ result
if ($failures.Count -gt 0)
{
    foreach ($f in $failures) { Write-Host $f }
    Write-Host ("[FAIL] differential: {0} mismatch(es), {1} cases, {2} metrics" -f $failures.Count, $caseCount, $metricCount)
    exit 1
}

Write-Host ("[PASS] differential: {0} cases, {1} metrics" -f $caseCount, $metricCount)
exit 0
