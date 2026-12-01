﻿# 打包 license 服务、cloudflared 与启停脚本为一个 zip
param(
    [string]$Output      = "",
    [string]$Cloudflared = "C:\Program Files (x86)\cloudflared\cloudflared.exe",
    [string]$Token       = "",
    [switch]$NoToken,
    [switch]$FrameworkDependent
)

$ErrorActionPreference = "Stop"

$repoRoot    = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
if ([string]::IsNullOrWhiteSpace($Output))
{
    $Output = Join-Path $repoRoot "out\license-deploy.zip"
}
$staging     = Join-Path $repoRoot "out\_license_pkg"
$serverDir   = Join-Path $staging "license-server"
$project     = Join-Path $repoRoot "source\server\MiniSoftRender.LicenseServer.csproj"
$templateDir = Join-Path $PSScriptRoot "package-template"

if (-not (Get-Command dotnet -ErrorAction SilentlyContinue))
{
    throw "未找到 dotnet,请先安装 .NET 9 SDK"
}
if (-not (Test-Path $project))
{
    throw "未找到项目文件: $project"
}
if (-not (Test-Path $Cloudflared))
{
    throw "未找到 cloudflared: $Cloudflared (可用 -Cloudflared 指定)"
}
if (-not (Test-Path $templateDir))
{
    throw "未找到脚本模板目录: $templateDir"
}

Write-Host "[1/5] 清理输出目录..."
if (Test-Path $staging)
{
    Remove-Item $staging -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $serverDir | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $staging "cloudflared") | Out-Null

Write-Host "[2/5] 发布授权服务..."
$publishArgs = @("publish",$project,"-c","Release","-o",$serverDir,"--nologo")
if (-not $FrameworkDependent)
{
    $publishArgs += @("-r","win-x64","--self-contained","true")
}
& dotnet @publishArgs
if ($LASTEXITCODE -ne 0)
{
    throw "dotnet publish 失败(退出码 $LASTEXITCODE)"
}

$keyPath    = Join-Path $serverDir "config\license_private_key.pem"
$settings   = Join-Path $serverDir "appsettings.json"
if (-not (Test-Path $keyPath))
{
    throw "发布输出缺少私钥: $keyPath"
}
if (-not (Test-Path $settings))
{
    throw "发布输出缺少 appsettings.json"
}

Write-Host "[3/5] 复制 cloudflared 与 token..."
Copy-Item $Cloudflared (Join-Path $staging "cloudflared\cloudflared.exe") -Force

if (-not $NoToken -and [string]::IsNullOrWhiteSpace($Token))
{
    $localToken = "C:\ProgramData\cloudflared\token"
    if (Test-Path $localToken)
    {
        $Token = (Get-Content $localToken -Raw).Trim()
        Write-Host "      使用本机 token: $localToken"
    }
}
if ($NoToken -or [string]::IsNullOrWhiteSpace($Token))
{
    Write-Warning "未写入隧道 token,部署后需在 token.txt 中手动填写"
    $Token = ""
}
$utf8NoBom = New-Object Text.UTF8Encoding($false)
[IO.File]::WriteAllText((Join-Path $staging "token.txt"),$Token,$utf8NoBom)

Write-Host "[4/5] 复制启停脚本..."
# PowerShell 脚本带 BOM,避免 Windows PowerShell 5 按 ANSI 解析中文
foreach ($name in @("start.ps1","stop.ps1"))
{
    $text = [IO.File]::ReadAllText((Join-Path $templateDir $name),[Text.Encoding]::UTF8)
    [IO.File]::WriteAllText((Join-Path $staging $name),$text,(New-Object Text.UTF8Encoding($true)))
}
foreach ($name in @("start.bat","stop.bat","README.txt"))
{
    Copy-Item (Join-Path $templateDir $name) (Join-Path $staging $name) -Force
}

Write-Host "[5/5] 生成压缩包..."
$outputDir = Split-Path $Output -Parent
if ([string]::IsNullOrWhiteSpace($outputDir))
{
    $outputDir = $repoRoot
}
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
if (Test-Path $Output)
{
    Remove-Item $Output -Force
}
Compress-Archive -Path (Join-Path $staging "*") -DestinationPath $Output -CompressionLevel Optimal

$size = [math]::Round((Get-Item $Output).Length / 1MB,1)
Write-Host ""
Write-Host "打包完成: $Output ($size MB)" -ForegroundColor Green
Get-ChildItem $staging | Select-Object Name,Length | Format-Table -AutoSize
if (-not $NoToken -and -not [string]::IsNullOrWhiteSpace($Token))
{
    Write-Host "注意: 压缩包内 token.txt 含真实 token,请勿外发。" -ForegroundColor Yellow
}
