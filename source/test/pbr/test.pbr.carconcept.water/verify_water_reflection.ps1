# verify_water_reflection.ps1
# 水面反射视觉验证脚本(配合 test.pbr.carconcept.water)
#
# 原理:
#   1) 运行测试并自动回读帧缓冲,保存"开启平面反射"截图;
#   2) 以 --no-reflection 再跑一次,水面绑定黑纹理,保存对照基线截图;
#   3) 逐像素比较两图的水面区域(画面中下部)与天空区域(画面顶部):
#        - 顶部区域(纯天空 + HUD)应几乎一致(证明差异只来自水面/倒影);
#        - 水面区域应有显著差异,且平均亮度上升(证明水面确实反射了场景/天空)。
#
# 说明:水面(40x40 平面)在地平线以上也有投影,水面/天空分界约在画面 13%~15% 处,
#       因此"非水面"参照区只取顶部 10%,水面统计区取 25%~100%。
#
# 用法:
#   powershell -ExecutionPolicy Bypass -File verify_water_reflection.ps1
#   powershell -ExecutionPolicy Bypass -File verify_water_reflection.ps1 -WarmupFrames 60
#
# 输出:
#   <脚本目录>\output\water_reflection_on.bmp / .png
#   <脚本目录>\output\water_reflection_off.bmp / .png
#   PASS/FAIL 与各项指标

[CmdletBinding()]
param(
    [string]$Exe = "",
    [string]$OutDir = "",
    [int]$WarmupFrames = 40
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Drawing

$root = $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($Exe)) {
    $Exe = [IO.Path]::GetFullPath((Join-Path $root "..\..\..\..\bin\WindowsDebugx64\test.pbr.carconcept.water.exe"))
}
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $root "output"
}
if (-not (Test-Path $Exe)) {
    Write-Host "[FAIL] 未找到测试程序: $Exe" -ForegroundColor Red
    exit 2
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$onPath  = Join-Path $OutDir "water_reflection_on.bmp"
$offPath = Join-Path $OutDir "water_reflection_off.bmp"
$onLog   = Join-Path $OutDir "water_reflection_on.log"
$offLog  = Join-Path $OutDir "water_reflection_off.log"

function Invoke-Capture {
    param([string]$OutFile, [string]$LogFile, [switch]$NoReflection)

    $argsList = @("--vulkan", "--capture", $OutFile, "--capture-frames", "$WarmupFrames")
    if ($NoReflection) { $argsList += "--no-reflection" }

    Write-Host ("运行: {0} {1}" -f (Split-Path $Exe -Leaf), ($argsList -join " "))
    Push-Location (Split-Path $Exe)
    try {
        & $Exe @argsList *> $LogFile
        $code = $LASTEXITCODE
    } finally {
        Pop-Location
    }
    if ($code -ne 0) {
        Write-Host "[FAIL] 进程退出码 $code,日志: $LogFile" -ForegroundColor Red
        Get-Content $LogFile -ErrorAction SilentlyContinue | Select-Object -Last 20
        exit 3
    }
    if (-not (Test-Path $OutFile)) {
        Write-Host "[FAIL] 没有生成截图: $OutFile" -ForegroundColor Red
        Get-Content $LogFile -ErrorAction SilentlyContinue | Select-Object -Last 20
        exit 3
    }
}

# 读取 BMP 为 32bpp BGRA 内存(行序为顶向下)
function Get-ImageData {
    param([string]$Path)

    $bmp  = New-Object System.Drawing.Bitmap($Path)
    $rect = New-Object System.Drawing.Rectangle(0, 0, $bmp.Width, $bmp.Height)
    $data = $bmp.LockBits(
        $rect,
        [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $bytes = New-Object byte[] ($data.Stride * $bmp.Height)
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bytes, 0, $bytes.Length)
    } finally {
        $bmp.UnlockBits($data)
        $bmp.Dispose()
    }
    return [pscustomobject]@{
        Width  = $rect.Width
        Height = $rect.Height
        Stride = $data.Stride
        Bytes  = $bytes
    }
}

# 两图在指定纵向区间内的平均绝对差与"显著差异像素占比"
function Compare-Region {
    param($A, $B, [double]$Y0, [double]$Y1, [int]$Step = 2)

    $sy = [int][Math]::Floor($A.Height * $Y0)
    $ey = [int][Math]::Floor($A.Height * $Y1)
    if ($ey -le $sy) { $ey = $sy + 1 }

    $sum = 0.0
    $big = 0
    $cnt = 0
    for ($y = $sy; $y -lt $ey; $y += $Step) {
        $oa = $y * $A.Stride
        $ob = $y * $B.Stride
        for ($x = 0; $x -lt $A.Width; $x += $Step) {
            $d = ([Math]::Abs([int]$A.Bytes[$oa]     - [int]$B.Bytes[$ob]) +
                  [Math]::Abs([int]$A.Bytes[$oa + 1] - [int]$B.Bytes[$ob + 1]) +
                  [Math]::Abs([int]$A.Bytes[$oa + 2] - [int]$B.Bytes[$ob + 2])) / 3.0
            $sum += $d
            if ($d -gt 12.0) { $big++ }
            $cnt++
            $oa += 4 * $Step
            $ob += 4 * $Step
        }
    }
    if ($cnt -eq 0) { return [pscustomobject]@{ Mean = 0.0; BigFrac = 0.0; Count = 0 } }
    return [pscustomobject]@{
        Mean    = $sum / $cnt
        BigFrac = $big / $cnt
        Count   = $cnt
    }
}

# 指定纵向区间的平均亮度(Rec.709)
function Measure-Luma {
    param($Img, [double]$Y0, [double]$Y1, [int]$Step = 2)

    $sy = [int][Math]::Floor($Img.Height * $Y0)
    $ey = [int][Math]::Floor($Img.Height * $Y1)
    if ($ey -le $sy) { $ey = $sy + 1 }

    $sum = 0.0
    $cnt = 0
    for ($y = $sy; $y -lt $ey; $y += $Step) {
        $o = $y * $Img.Stride
        for ($x = 0; $x -lt $Img.Width; $x += $Step) {
            $b = [double]$Img.Bytes[$o]
            $g = [double]$Img.Bytes[$o + 1]
            $r = [double]$Img.Bytes[$o + 2]
            $sum += 0.0722 * $b + 0.7152 * $g + 0.2126 * $r
            $cnt++
            $o += 4 * $Step
        }
    }
    if ($cnt -eq 0) { return 0.0 }
    return $sum / $cnt
}

function Convert-ToPng {
    param([string]$BmpPath)
    $png = [IO.Path]::ChangeExtension($BmpPath, ".png")
    try {
        $bmp = New-Object System.Drawing.Bitmap($BmpPath)
        $bmp.Save($png, [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        return $png
    } catch {
        return $null
    }
}

# ---------------------------------------------------------------- 主流程
Invoke-Capture -OutFile $onPath  -LogFile $onLog
Invoke-Capture -OutFile $offPath -LogFile $offLog -NoReflection

$on  = Get-ImageData $onPath
$off = Get-ImageData $offPath

if ($on.Width -ne $off.Width -or $on.Height -ne $off.Height) {
    Write-Host ("[FAIL] 两张截图尺寸不一致: {0}x{1} vs {2}x{3}" -f `
        $on.Width, $on.Height, $off.Width, $off.Height) -ForegroundColor Red
    exit 4
}

# 顶部 10%:纯天空 + HUD,除水面外不应有变化
$top = Compare-Region -A $on -B $off -Y0 0.00 -Y1 0.10
# 25%~100%:水面(含车体倒影),开启反射后应出现明显变化
$water = Compare-Region -A $on -B $off -Y0 0.25 -Y1 1.00
# 水面亮度的提升(反射内容替代了黑纹理)
$lumaOn  = Measure-Luma -Img $on  -Y0 0.25 -Y1 1.00
$lumaOff = Measure-Luma -Img $off -Y0 0.25 -Y1 1.00
$lumaDelta = $lumaOn - $lumaOff

$pngOn  = Convert-ToPng $onPath
$pngOff = Convert-ToPng $offPath

Write-Host ""
Write-Host "==== 水面反射视觉验证 ===="
Write-Host ("截图尺寸      : {0}x{1}" -f $on.Width, $on.Height)
Write-Host ("顶部差异均值  : {0,8:F3}  (应 <= 2.0,证明差异只来自水面)" -f $top.Mean)
Write-Host ("水面差异均值  : {0,8:F3}  (应 >  2.0)" -f $water.Mean)
Write-Host ("水面显著差异比: {0,8:P1}  (应 > 10%)" -f $water.BigFrac)
Write-Host ("水面亮度提升  : {0,8:F3}  (应 >  1.0)" -f $lumaDelta)
Write-Host ("开启反射截图  : {0}" -f $pngOn)
Write-Host ("关闭反射截图  : {0}" -f $pngOff)
Write-Host ""

$pass = ($top.Mean -le 2.0) -and
        ($water.Mean -gt 2.0) -and
        ($water.BigFrac -gt 0.10) -and
        ($lumaDelta -gt 1.0)

if ($pass) {
    Write-Host "[PASS] 水面区域差异显著且非水面区域一致,平面反射生效。" -ForegroundColor Green
    exit 0
} else {
    Write-Host "[FAIL] 水面反射未通过视觉校验,请查看上面两张截图。" -ForegroundColor Red
    exit 1
}
