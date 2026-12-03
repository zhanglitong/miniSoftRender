# 一键启动:拉起授权服务 → 启动 cloudflared 快速隧道 → 把公网地址写入 Gitee
# 隧道意外退出时会自动重建并重新写入新地址
param(
    [string]$Repo        = "cjzhang_zlt/lic",
    [string]$Branch      = "master",
    [string]$FileName    = "http.txt",
    [string]$LocalUrl    = "http://127.0.0.1:5080",
    [string]$Cloudflared = "D:\miniSoftRender\cloudflared.exe",
    [string]$ServerExe   = "D:\miniSoftRender\build\server\bin\MiniSoftRender.LicenseServer\Debug\net9.0\MiniSoftRender.LicenseServer.exe",
    [switch]$NoServer,
    [string]$User        = $env:GITEE_USER,
    [string]$Password    = $env:GITEE_PASS,
    [string]$Token       = $env:GITEE_TOKEN,
    [string]$WorkDir     = (Join-Path $env:TEMP "fepk-license-tunnel")
)

$ErrorActionPreference = "Stop"

function Get-CredUrl
{
    if (-not [string]::IsNullOrWhiteSpace($Token))
    {
        return "https://oauth2:$Token@gitee.com/$Repo.git"
    }
    if ([string]::IsNullOrWhiteSpace($User) -or [string]::IsNullOrWhiteSpace($Password))
    {
        throw "缺少 Gitee 凭据:请设置环境变量 GITEE_TOKEN,或 GITEE_USER / GITEE_PASS"
    }
    $u  =   [uri]::EscapeDataString($User)
    $p  =   [uri]::EscapeDataString($Password)
    return  "https://${u}:${p}@gitee.com/$Repo.git"
}

function Invoke-Git
{
    param([string[]]$Arguments)
    & git @Arguments
    if ($LASTEXITCODE -ne 0)
    {
        throw "git $($Arguments -join ' ') 失败(退出码 $LASTEXITCODE)"
    }
}

function Initialize-Repo
{
    $clean  =   "https://gitee.com/$Repo.git"
    if (-not (Test-Path (Join-Path $WorkDir ".git")))
    {
        if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
        Invoke-Git @("clone","--depth","1",$clean,$WorkDir)
        return
    }
    Invoke-Git @("-C",$WorkDir,"remote","set-url","origin",$clean)
    Invoke-Git @("-C",$WorkDir,"fetch","--depth","1","origin",$Branch)
    Invoke-Git @("-C",$WorkDir,"reset","--hard","FETCH_HEAD")
}

function Read-SharedText
{
    param([string]$Path)
    if (-not (Test-Path $Path)) { return "" }
    try
    {
        # cloudflared 正在写日志,必须以共享方式打开,否则 ReadAllText 会抛 IOException
        $fs =   [IO.File]::Open($Path,"Open","Read","ReadWrite")
        $sr =   New-Object IO.StreamReader($fs)
        $t  =   $sr.ReadToEnd()
        $sr.Close()
        return  $t
    }
    catch
    {
        return  ""
    }
}

function Publish-Url
{
    param([string]$Url)

    $path   =   Join-Path $WorkDir $FileName
    [IO.File]::WriteAllText($path,$Url,(New-Object System.Text.UTF8Encoding($false)))

    Invoke-Git @("-C",$WorkDir,"add",$FileName)

    $name   =   if ([string]::IsNullOrWhiteSpace($User)) { "fepk-tunnel" } else { $User }
    $mail   =   "$name@users.noreply.gitee.com"
    & git -C $WorkDir -c "user.name=$name" -c "user.email=$mail" commit -m "update tunnel url" | Out-Null
    if ($LASTEXITCODE -ne 0)
    {
        Write-Host "地址未变化,跳过提交"
    }

    $cred   =   Get-CredUrl
    & git -C $WorkDir push $cred "HEAD:$Branch"
    if ($LASTEXITCODE -ne 0)
    {
        Write-Host "推送被拒绝,尝试同步后重试"
        Invoke-Git @("-C",$WorkDir,"pull","--rebase",$cred,$Branch)
        & git -C $WorkDir push $cred "HEAD:$Branch"
        if ($LASTEXITCODE -ne 0)
        {
            throw "推送 Gitee 失败"
        }
    }
    Write-Host "已写入 Gitee: $FileName = $Url"
}

function Test-PortOpen
{
    param([int]$Port)
    $client =   New-Object System.Net.Sockets.TcpClient
    try
    {
        $client.Connect("127.0.0.1",$Port)
        return  $client.Connected
    }
    catch
    {
        return  $false
    }
    finally
    {
        $client.Close()
    }
}

function Ensure-Server
{
    $uri    =   [uri]$LocalUrl
    $port   =   if ($uri.Port -gt 0) { $uri.Port } else { 80 }

    if (Test-PortOpen $port)
    {
        Write-Host "授权服务已在运行: $LocalUrl"
        return
    }
    if (-not (Test-Path $ServerExe))
    {
        throw "未找到授权服务: $ServerExe"
    }

    Write-Host "启动授权服务: $ServerExe"
    $script:serverProc  =   Start-Process -FilePath $ServerExe `
        -WorkingDirectory (Split-Path $ServerExe -Parent) `
        -PassThru -WindowStyle Hidden

    $deadline   =   (Get-Date).AddSeconds(30)
    while ((Get-Date) -lt $deadline -and -not (Test-PortOpen $port))
    {
        Start-Sleep -Milliseconds 500
    }
    if (-not (Test-PortOpen $port))
    {
        throw "授权服务未能在 30 秒内监听 $port,请检查配置(私钥/数据库目录)"
    }
    Write-Host "授权服务已就绪: $LocalUrl"
}

if (-not (Test-Path $Cloudflared))
{
    throw "未找到 cloudflared: $Cloudflared"
}
if (-not (Get-Command git -ErrorAction SilentlyContinue))
{
    throw "未找到 git,请先安装"
}

Initialize-Repo

$serverProc =   $null
if (-not $NoServer)
{
    Ensure-Server
}
Write-Host "隧道回源地址: $LocalUrl"

$proc       =   $null
$attempt    =   0
try
{
    while ($true)
    {
        $outLog =   Join-Path $WorkDir "cloudflared.out.log"
        $errLog =   Join-Path $WorkDir "cloudflared.err.log"
        Remove-Item $outLog,$errLog -ErrorAction SilentlyContinue

        $proc   =   Start-Process -FilePath $Cloudflared `
            -ArgumentList @("tunnel","--url",$LocalUrl,"--no-autoupdate") `
            -PassThru -WindowStyle Hidden `
            -RedirectStandardOutput $outLog -RedirectStandardError $errLog

        $url        =   $null
        $deadline   =   (Get-Date).AddSeconds(45)
        while (-not $url -and (Get-Date) -lt $deadline -and -not $proc.HasExited)
        {
            Start-Sleep -Milliseconds 500
            $text   =   (Read-SharedText $errLog) + (Read-SharedText $outLog)
            if ($text -match "https://[a-zA-Z0-9-]+\.trycloudflare\.com")
            {
                $url    =   $matches[0]
            }
        }

        if (-not $url)
        {
            # Cloudflare 对匿名隧道按 IP 限流,常见 429,退避后重试
            if (-not $proc.HasExited) { Stop-Process -Id $proc.Id -Force }
            $attempt++
            if ($attempt -ge 10)
            {
                throw "连续 $attempt 次未能创建隧道,请检查网络或日志: $errLog"
            }
            Write-Host "第 $attempt 次创建隧道失败,30 秒后重试"
            Start-Sleep -Seconds 30
            continue
        }

        $attempt    =   0
        Publish-Url $url
        Write-Host "隧道已启动,按 Ctrl+C 停止(停止后地址失效)"
        $proc.WaitForExit()
        Write-Host "隧道已退出,5 秒后自动重建"
        Start-Sleep -Seconds 5
    }
}
finally
{
    if ($proc -and -not $proc.HasExited)
    {
        Stop-Process -Id $proc.Id -Force
    }
    if ($serverProc -and -not $serverProc.HasExited)
    {
        Write-Host "停止授权服务"
        Stop-Process -Id $serverProc.Id -Force
    }
}
