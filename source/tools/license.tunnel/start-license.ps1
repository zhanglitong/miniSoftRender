# 一键启动授权服务:检查 cloudflared 隧道服务,启动本机 LicenseServer,
# 等待 5080 就绪后输出本地与公网访问地址。Ctrl+C 结束前台服务。
param(
    [string]$Project   = (Join-Path $PSScriptRoot "..\..\server\MiniSoftRender.LicenseServer.csproj"),
    [string]$LocalUrl  = "http://127.0.0.1:5080",
    [string]$PublicUrl = "https://license.fastearth.asia",
    [switch]$NoServer
)

$ErrorActionPreference = "Stop"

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

function Show-TunnelState
{
    $service = Get-Service cloudflared -ErrorAction SilentlyContinue
    if ($null -eq $service)
    {
        Write-Host "[提示] 未找到 cloudflared 服务,请先以管理员身份执行:" -ForegroundColor Yellow
        Write-Host "       cloudflared.exe service install <隧道TOKEN>" -ForegroundColor Yellow
        return
    }

    if ($service.Status -ne "Running")
    {
        Write-Host "[信息] cloudflared 服务未运行,正在启动..." -ForegroundColor Yellow
        try
        {
            Start-Service cloudflared
        }
        catch
        {
            Write-Host "[警告] 启动 cloudflared 服务失败(可能需要管理员权限): $($_.Exception.Message)" -ForegroundColor Red
        }
        $service.Refresh()
    }

    Write-Host "[信息] cloudflared 服务状态: $($service.Status)" -ForegroundColor Green
}

Write-Host "========================================"
Write-Host " MiniSoftRender License Server 启动脚本"
Write-Host "========================================"

Show-TunnelState

$uri  = [Uri]$LocalUrl
$port = if ($uri.Port -gt 0) { $uri.Port } else { 80 }

$serverProcess = $null
if (Test-TcpPort -HostName $uri.Host -Port $port)
{
    Write-Host "[信息] 检测到 $LocalUrl 已在监听,跳过启动" -ForegroundColor Green
}
elseif ($NoServer)
{
    Write-Host "[信息] 已指定 -NoServer,不启动服务端" -ForegroundColor Yellow
}
else
{
    if (-not (Get-Command dotnet -ErrorAction SilentlyContinue))
    {
        throw "未找到 dotnet,请先安装 .NET 9 SDK"
    }
    if (-not (Test-Path $Project))
    {
        throw "未找到项目文件: $Project"
    }

    Write-Host "[信息] 启动授权服务: $Project" -ForegroundColor Green
    $serverProcess = Start-Process -FilePath "dotnet" `
        -ArgumentList @("run","--project",$Project,"--no-launch-profile") `
        -PassThru -NoNewWindow

    $deadline = (Get-Date).AddSeconds(90)
    while (-not $serverProcess.HasExited -and (Get-Date) -lt $deadline)
    {
        Start-Sleep -Milliseconds 800
        if (Test-TcpPort -HostName $uri.Host -Port $port)
        {
            break
        }
    }

    if ($serverProcess.HasExited)
    {
        throw "授权服务进程提前退出(退出码 $($serverProcess.ExitCode))"
    }
    if (-not (Test-TcpPort -HostName $uri.Host -Port $port))
    {
        Stop-Process -Id $serverProcess.Id -Force
        throw "等待 $LocalUrl 就绪超时,请检查端口或项目配置"
    }
}

Write-Host ""
Write-Host "本地地址: $LocalUrl" -ForegroundColor Cyan
Write-Host "公网地址: $PublicUrl" -ForegroundColor Cyan
Write-Host "隧道服务: Get-Service cloudflared / Restart-Service cloudflared" -ForegroundColor DarkGray

if ($null -ne $serverProcess)
{
    Write-Host "[信息] 服务运行中,按 Ctrl+C 停止" -ForegroundColor Green
    try
    {
        $serverProcess.WaitForExit()
    }
    finally
    {
        if (-not $serverProcess.HasExited)
        {
            Stop-Process -Id $serverProcess.Id -Force
        }
    }
}
