﻿# 停止 license 服务与 cloudflared 隧道(需要管理员权限,脚本会自动请求提升)

$ErrorActionPreference = "Stop"
$root    = $PSScriptRoot
$pidFile = Join-Path $root "license-server.pid"

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator))
{
    Write-Host "需要管理员权限,正在请求提升..." -ForegroundColor Yellow
    Start-Process powershell.exe -Verb RunAs -ArgumentList @(
        "-NoProfile","-ExecutionPolicy","Bypass","-File","`"$PSCommandPath`""
    )
    exit
}

Write-Host "========================================"
Write-Host " 停止 MiniSoftRender License Server"
Write-Host "========================================"

# 停止服务端
$stopped = $false
if (Test-Path $pidFile)
{
    $serverPid = 0
    $text = (Get-Content $pidFile -Raw).Trim()
    if ([int]::TryParse($text,[ref]$serverPid))
    {
        $process = Get-Process -Id $serverPid -ErrorAction SilentlyContinue
        if ($null -ne $process)
        {
            Stop-Process -Id $serverPid -Force
            Write-Host "已停止服务端进程 PID $serverPid" -ForegroundColor Green
            $stopped = $true
        }
    }
    Remove-Item $pidFile -Force -ErrorAction SilentlyContinue
}
if (-not $stopped)
{
    $processList = Get-Process -Name "MiniSoftRender.LicenseServer" -ErrorAction SilentlyContinue
    if ($null -ne $processList)
    {
        $processList | Stop-Process -Force
        Write-Host "已停止服务端进程" -ForegroundColor Green
    }
    else
    {
        Write-Host "服务端未在运行" -ForegroundColor Yellow
    }
}

# 停止隧道服务
$service = Get-Service cloudflared -ErrorAction SilentlyContinue
if ($null -eq $service)
{
    Write-Host "未安装 cloudflared 服务" -ForegroundColor Yellow
}
elseif ($service.Status -eq "Running")
{
    Stop-Service cloudflared -Force
    Write-Host "已停止 cloudflared 服务" -ForegroundColor Green
}
else
{
    Write-Host "cloudflared 服务未运行" -ForegroundColor Yellow
}

Write-Host ""
Write-Host "停止完成" -ForegroundColor Cyan
