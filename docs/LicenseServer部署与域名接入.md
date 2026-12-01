# 授权服务器部署与域名接入（Cloudflare Tunnel）

本文记录 `MiniSoftRender.LicenseServer` 通过 Cloudflare 隧道发布到自有域名的完整配置流程，后续可直接按步骤复现。

---

## 1. 架构

```text
客户端 / 浏览器
      │  HTTPS
      ▼
https://license.fastearth.asia     ← Cloudflare 边缘节点（自动签发证书）
      │  Cloudflare Tunnel（出站加密连接）
      ▼
cloudflared Windows 服务（本机）
      │  http://localhost:5080
      ▼
MiniSoftRender.LicenseServer（ASP.NET Core，监听 [::]:5080）
```

特点：不需要公网 IP、不需要在路由器开放端口、不需要给源站配证书。

---

## 2. 前置条件

| 项目 | 要求 |
|---|---|
| 域名 | 已注册（本文为阿里云注册的 `fastearth.asia`） |
| DNS 托管 | Cloudflare（免费计划即可） |
| 操作系统 | Windows，管理员权限 |
| .NET | .NET 9 SDK（项目目标框架 `net9.0`） |
| cloudflared | 已安装，默认路径 `C:\Program Files (x86)\cloudflared\cloudflared.exe` |
| 服务端 | `source/server/MiniSoftRender.LicenseServer.csproj` |

---

## 3. 域名托管到 Cloudflare

### 3.1 在 Cloudflare 添加站点

1. 登录 Cloudflare → 账户首页 → **Add a domain**
2. 输入域名（如 `fastearth.asia`）→ Continue → 选择 **Free** 计划
3. DNS 记录页可以直接点“继续前往激活”（使用 Tunnel 时记录由路由自动生成）
4. 记下 Cloudflare 分配的 **两条名称服务器**，例如：

```text
buck.ns.cloudflare.com
keyla.ns.cloudflare.com
```

> 每个域名分配到的名称不同，以 Cloudflare 页面显示为准。

### 3.2 在阿里云修改 DNS 服务器

1. 阿里云控制台 → 域名 → **域名列表** → 管理 → **DNS 修改**（或批量操作 → DNS 修改）
2. 在“域名列表”输入框填写域名（**必须填，否则提交无对象**）：

```text
fastearth.asia
```

3. DNS 设置选择 **自定义 DNS**，填写 Cloudflare 给的两条名称服务器
4. 删除原来的 `dns15.hichina.com`、`dns16.hichina.com`
5. 点 **提交**，并在“批量操作记录”中确认状态为“执行成功”

### 3.3 检查并关闭 DNSSEC（重要）

DNSSEC 开启时切换 NS 会导致域名解析失败。

Windows 的 `nslookup` 不支持 `DS` 查询类型，请用：

```powershell
Resolve-DnsName -Name fastearth.asia -Type DS -Server 8.8.8.8 -DnsOnly
```

- 返回 `asia SOA` 或空：未开启 DNSSEC，无需处理
- 返回 `DS` 记录：到阿里云域名控制台 → 管理 → **域名安全 / DNSSEC** 中关闭后再切换 NS

### 3.4 确认生效

```powershell
# 查看注册局侧 NS（可绕过本地缓存）
Resolve-DnsName -Name fastearth.asia -Type NS -Server 1.1.1.1
```

也可查询注册局 RDAP：

```powershell
Invoke-RestMethod "https://rdap.org/domain/fastearth.asia" | Select-Object status,nameservers
```

显示 `buck` / `keyla.ns.cloudflare.com` 即表示注册局已更新；Cloudflare 站点状态变为 **Active** 后即可继续。

> 注意：`223.5.5.5` 等递归 DNS 可能有旧缓存，短时间内仍返回 `hichina`，属正常现象，等待 TTL 过期或执行 `ipconfig /flushdns`。

---

## 4. 创建命名隧道

### 4.1 初始化 Zero Trust

首次使用需设置 team name 并选择 **Free** 计划：

```text
https://one.dash.cloudflare.com/
```

### 4.2 创建隧道

1. Zero Trust → **网络（Networks） → 隧道（Tunnels）**
2. **创建隧道** → 类型选 **Cloudflared** → 名称填 `license`
3. 环境选 **Windows / 64-bit**
4. 复制页面给出的安装命令（含 token）

### 4.3 安装为 Windows 服务

以**管理员**身份打开 PowerShell 执行：

```powershell
cloudflared.exe service install <隧道TOKEN>
```

如果 `cloudflared` 不在 PATH，可使用完整路径：

```powershell
& "C:\Program Files (x86)\cloudflared\cloudflared.exe" service install <隧道TOKEN>
```

检查服务：

```powershell
Get-Service cloudflared
```

预期：

```text
Status    : Running
StartType : Automatic
```

> token 具备该隧道的完整访问权限，不要提交到仓库或发到公开渠道。泄露后可在隧道详情右侧 **轮换令牌**，然后重新执行 `service install`。

### 4.4 服务启动参数与 token 管理

`service install` 会把启动参数和 token 一并写入 Windows 服务，安装后无需再手动填写。本机实际配置（可用 `sc.exe qc cloudflared` 查看）：

```text
BINARY_PATH_NAME   : "C:\Program Files (x86)\cloudflared\cloudflared.exe" tunnel run --token-file C:\ProgramData\cloudflared\token
START_TYPE         : AUTO_START
SERVICE_START_NAME : LocalSystem
```

- `tunnel run`：运行命名隧道（当前为 `license`）
- `--token-file C:\ProgramData\cloudflared\token`：从文件读取隧道 token，安装时自动写入
- `AUTO_START`：开机自动启动
- `LocalSystem`：以系统账户运行

更换 token（在 Cloudflare 隧道详情点击“轮换令牌”后）：

```powershell
cloudflared.exe service install <新TOKEN>
Restart-Service cloudflared
```

手动运行等价命令：

```powershell
# 与系统服务相同:从 token 文件启动
cloudflared tunnel run --token-file C:\ProgramData\cloudflared\token

# 直接指定 token
cloudflared tunnel run --token <隧道TOKEN>
```

> `C:\ProgramData\cloudflared\token` 与安装命令中的 token 均为敏感信息，不要提交到仓库或外发。

#### 本次部署实际值（敏感）

> **该小节包含真实隧道凭证，仅用于本机部署记录。提交到 Git 或对外分享前必须删除本节，或把该文档加入 `.gitignore`。**

| 项目 | 值 |
|---|---|
| 域名 | `fastearth.asia` |
| 公网地址 | `https://license.fastearth.asia` |
| 隧道名称 | `license` |
| 隧道 ID | `18788103-2ca7-4993-ad6a-492578878b2c` |
| token 文件 | `C:\ProgramData\cloudflared\token` |

隧道 token：

```text
eyJhIjoiZTI1MTM2OGJlYTVhYjg2Y2VhZTMzYmVkZGY3OWMxYjIiLCJ0IjoiMTg3ODgxMDMtMmNhNy00OTkzLWFkNmEtNDkyNTc4ODc4YjJjIiwicyI6Ill6TmxaalF3T1RZdE5EUXlNeTAwTW1NMExUa3dZVEF0WXpZelpEZ3hZelZpT1RKaSJ9
```

安装命令（可直接复制执行）：

```powershell
cloudflared.exe service install eyJhIjoiZTI1MTM2OGJlYTVhYjg2Y2VhZTMzYmVkZGY3OWMxYjIiLCJ0IjoiMTg3ODgxMDMtMmNhNy00OTkzLWFkNmEtNDkyNTc4ODc4YjJjIiwicyI6Ill6TmxaalF3T1RZdE5EUXlNeTAwTW1NMExUa3dZVEF0WXpZelpEZ3hZelZpT1RKaSJ9
```

---

## 5. 添加公共路由

1. 隧道页面 → 路由数量为 0 → **+ 添加路由**
2. 类型选择 **已发布的应用程序**（Public Hostname）
3. 填写：

| 字段 | 值 |
|---|---|
| 子域名 | `license` |
| 域 | `fastearth.asia` |
| 路径 | 留空 |
| Service URL | `http://localhost:5080` |

4. 点 **添加路由**

保存后 Cloudflare 自动创建代理 CNAME（`license` → `<隧道ID>.cfargotunnel.com`），无需手动添加 DNS 记录。

---

## 6. 启动授权服务器

### 6.1 手动启动（开发/临时使用）

```powershell
cd e:\miniSoftRender
dotnet run --project source\server\MiniSoftRender.LicenseServer.csproj --no-launch-profile
```

或直接运行一键启动脚本（自动检查 cloudflared 服务、启动服务端并等待 5080 就绪）：

```powershell
powershell -ExecutionPolicy Bypass -File source\tools\license.tunnel\start-license.ps1
```

可选参数：`-NoServer` 只检查隧道不启动服务端；`-LocalUrl`、`-PublicUrl` 可覆盖默认地址。

说明：

- 必须加 `--no-launch-profile`，否则会使用 `launchSettings.json` 里的 `62446/62447` 端口
- 正式监听地址来自 [appsettings.json](../source/server/appsettings.json)：

```json
"Urls": "http://[::]:5080"
```

本地验证：

```powershell
Invoke-WebRequest http://localhost:5080 -UseBasicParsing
Get-NetTCPConnection -LocalPort 5080 -State Listen
```

### 6.2 生产部署（推荐：发布后注册 Windows 服务）

```powershell
dotnet publish source\server\MiniSoftRender.LicenseServer.csproj -c Release -o C:\services\license
```

注册并启动服务（管理员）：

```powershell
sc.exe create MiniSoftRenderLicense binPath= "C:\services\license\MiniSoftRender.LicenseServer.exe" start= auto
sc.exe start MiniSoftRenderLicense
```

说明：

- `config\license_private_key.pem` 已配置为随发布拷贝
- 数据库路径 `data/license.db` 相对于程序目录，首次运行会自动建库
- 服务停止/重启：

```powershell
sc.exe stop MiniSoftRenderLicense
sc.exe start MiniSoftRenderLicense
```

---

## 7. 验证公网访问

先确认隧道路由已保存，然后：

```powershell
Resolve-DnsName license.fastearth.asia -Server 1.1.1.1
curl.exe -sS -o NUL -w "code=%{http_code} ssl_verify=%{ssl_verify_result}`n" https://license.fastearth.asia
```

预期：

```text
code=200 ssl_verify=0
```

页面标题应为：

```html
<title>miniSoftRender 授权中心</title>
```

如果本机 DNS 尚未刷新，可通过指定 IP 验证（绕过本地解析）：

```powershell
curl.exe -sS -I --resolve license.fastearth.asia:443:172.67.197.77 https://license.fastearth.asia
```

> `HEAD` 请求返回 `405` 属正常，服务端只允许 `GET/POST`；用 `GET` 验证即可。

本地 DNS 修复：

```powershell
ipconfig /flushdns
```

---

## 8. 客户端切换到固定域名

1. 隧道跑通后，客户端不再需要读取 Gitee 上 `http.txt` 的随机 `trycloudflare` 地址
2. 将授权服务器地址固定为：

```text
https://license.fastearth.asia
```

3. FEPKUNPack 的激活地址已固定为常量 `kLicenseServerUrl`（见 `source/tools/FEPKUNPack/main.cpp`），不再下载 Gitee 的 `http.txt`
4. 停用 [publish-tunnel.ps1](../source/tools/license.tunnel/publish-tunnel.ps1) 的匿名隧道循环，避免与正式域名并存；脚本保留作为临时备用入口，需要时再手动启动

---

## 9. 常见问题

| 现象 | 原因 | 处理 |
|---|---|---|
| 页面 502 / Cloudflare 1033 | 本地 5080 服务未启动 | `Get-NetTCPConnection -LocalPort 5080` 检查，重新启动服务端 |
| 1016 Origin DNS error | 隧道断开或路由未生效 | `Get-Service cloudflared`，`Restart-Service cloudflared` |
| 1014 CNAME Cross-User 冲突 | 同名记录被手动占用 | 删除该主机名原有 A/AAAA/CNAME，再重新添加路由 |
| 域名无法解析 | NS 未生效或本地缓存 | 用 `1.1.1.1` / RDAP 检查注册局；`ipconfig /flushdns` |
| 证书错误 | 边缘证书尚未签发 | 等待几分钟；SSL/TLS → Edge Certificates 查看状态 |
| 405 Method Not Allowed | 使用了 HEAD 请求 | 改用 GET，属正常行为 |
| 修改路由后仍 404 | 缓存或路径不匹配 | 检查路径是否为空、服务 URL 是否为 `http://localhost:5080` |

---

## 10. 运维速查

```powershell
# 隧道服务
Get-Service cloudflared
Restart-Service cloudflared
Stop-Service cloudflared

# 授权服务（手动方式）
Get-Process -Name MiniSoftRender.LicenseServer -ErrorAction SilentlyContinue
Get-NetTCPConnection -LocalPort 5080 -State Listen

# 域名与 NS
Resolve-DnsName fastearth.asia -Type NS -Server 1.1.1.1
Resolve-DnsName license.fastearth.asia -Server 1.1.1.1

# 公网访问
curl.exe -sS -o NUL -w "%{http_code}`n" https://license.fastearth.asia
```

安全注意：

- 隧道 token、`config/license_private_key.pem` 均属敏感信息，不要提交或外发
- 路由/隧道变更后，先在 Cloudflare 页面确认状态为 Connected / 健康
- 建议服务端以 Windows 服务方式常驻，避免因终端关闭导致 502
