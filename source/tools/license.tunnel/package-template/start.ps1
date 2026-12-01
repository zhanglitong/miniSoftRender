﻿# 启动 license 服务与 cloudflared 隧道(需要管理员权限,脚本会自动请求提升)
param(
    [string]$LocalUrl  = "http://127.0.0.1:5080",
    [string]$PublicUrl = "https://license.fastearth.asia"
)

$ErrorActionPreference = "Stop"
$root      = $PSScriptRoot
$serverDir = Join-Path $root "license-server"
$serverExe = Join-Path $serverDir "MiniSoftRender.LicenseServer.exe"
$cloudflared = Join-Path $root "cloudflared\cloudflared.exe"
$tokenFile = Join-Path $root "token.txt"
$pidFile   = Join-Path $root "license-server.pid"

# 管理员权限检查,不足时自动提升
$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator))
{
    Write-Host "需要管理员权限,正在请求提升..." -ForegroundColor Yellow
    Start-Process powershell.exe -Verb RunAs -ArgumentList @(
        "-NoProfile","-ExecutionPolicy","Bypass","-File","`"$PSCommandPath`"",
        "-LocalUrl","`"$LocalUrl`"","-PublicUrl","`"$PublicUrl`""
    )
    exit
}

function Test-TcpPort
{
    param([string]$HostName,[int]$Port,[int]$TimeoutMs = 800)
    $client = New-Object Net.Sockets.TcpClient
    try
    {
        $task = $client.ConnectAsync($HostName,$Port)
        if (-not $task.Wait($TimeoutMs))
        {
            return $false
        }
        return $client.Connected
    }
    catch
    {
        return $false
    }
    finally
    {
        $client.Dispose()
    }
}

Write-Host "========================================"
Write-Host " MiniSoftRender License Server"
Write-Host "========================================"

# 读取隧道 token
$token = ""
if (Test-Path $tokenFile)
{
    $token = (Get-Content $tokenFile -Raw).Trim()
}
if ([string]::IsNullOrWhiteSpace($token))
{
    throw "token.txt 为空,请先填入隧道 token 再运行 start.bat"
}

# 确保 cloudflared 服务存在并运行
$service = Get-Service cloudflared -ErrorAction SilentlyContinue
if ($null -eq $service)
{
    if (-not (Test-Path $cloudflared))
    {
        throw "未找到 cloudflared.exe: $cloudflared"
    }
    Write-Host "安装 cloudflared 服务..." -ForegroundColor Green
    & $cloudflared service install $token
    if ($LASTEXITCODE -ne 0)
    {
        throw "cloudflared 服务安装失败(退出码 $LASTEXITCODE)"
    }
    $service = Get-Service cloudflared
}
if ($service.Status -ne "Running")
{
    Write-Host "启动 cloudflared 服务..." -ForegroundColor Green
    Start-Service cloudflared
    $service.WaitForStatus("Running","00:00:15")
}
Write-Host "cloudflared 服务: $((Get-Service cloudflared).Status)" -ForegroundColor Green

# 启动服务端
$uri  = [Uri]$LocalUrl
$port = if ($uri.Port -gt 0) { $uri.Port } else { 5080 }

if (Test-TcpPort -HostName $uri.Host -Port $port)
{
    Write-Host "检测到 $LocalUrl 已在监听,跳过服务端启动" -ForegroundColor Yellow
}
else
{
    if (-not (Test-Path $serverExe))
    {
        throw "未找到服务端: $serverExe"
    }
    Write-Host "启动服务端: $serverExe" -ForegroundColor Green
    $server = Start-Process -FilePath $serverExe -WorkingDirectory $serverDir -PassThru
    $server.Id | Set-Content -Path $pidFile -Encoding ASCII

    $deadline = (Get-Date).AddSeconds(60)
    while ((Get-Date) -lt $deadline)
    {
        Start-Sleep -Milliseconds 500
        if (Test-TcpPort -HostName $uri.Host -Port $port)
        {
            break
        }
        if ($server.HasExited)
        {
            throw "服务端提前退出(退出码 $($server.ExitCode)),请查看服务端窗口日志"
        }
    }
    if (-not (Test-TcpPort -HostName $uri.Host -Port $port))
    {
        throw "等待 $LocalUrl 就绪超时"
    }
}

Write-Host ""
Write-Host "本地地址: $LocalUrl" -ForegroundColor Cyan
Write-Host "公网地址: $PublicUrl" -ForegroundColor Cyan
Write-Host "停止服务: 运行 stop.bat" -ForegroundColor DarkGray
