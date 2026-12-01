MiniSoftRender License Server 部署包
=====================================

目录说明
--------
license-server\   ASP.NET Core 授权服务(已发布)
cloudflared\      cloudflared.exe
token.txt         隧道 token(敏感文件,请勿外发)
start.bat         一键启动服务端与隧道
stop.bat          一键停止服务端与隧道
license-server.pid 启动后生成,记录服务端进程号

使用方法
--------
1. 在 token.txt 中填入 Cloudflare 隧道 token(打包时如已包含则无需修改)
2. 双击 start.bat,按提示允许管理员权限
3. 看到“本地地址 / 公网地址”即启动成功
4. 停止时双击 stop.bat

默认地址
--------
本地: http://127.0.0.1:5080
公网: https://license.fastearth.asia

说明
----
- start.bat 会自动安装/启动 cloudflared Windows 服务,并启动服务端
- 服务端工作目录为 license-server,数据库首次运行自动创建于 license-server\data
- stop.bat 会停止服务端进程和 cloudflared 服务
- token.txt 与 config\license_private_key.pem 均属敏感信息,不要提交或外发
- 需要 Windows 管理员权限;若为自包含发布,无需额外安装 .NET 运行时
