namespace MiniSoftRender.LicenseServer;

/// <summary>服务端配置（appsettings.json 的 License/Sms 节）。</summary>
public sealed class LicenseServerOptions
{
    /// <summary>RSA 私钥（PKCS#1 PEM），仅保存在服务端。</summary>
    public string PrivateKeyPath { get; set; } = "config/license_private_key.pem";

    /// <summary>SQLite 数据库文件路径（相对内容根目录）。</summary>
    public string DatabasePath { get; set; } = "data/license.db";

    /// <summary>
    /// 拼激活/订阅页面链接时使用的兜底基地址。正常情况下优先使用客户端请求的 Host
    /// （IPv4 字面量、IPv6 字面量、域名均可原样生效），仅在请求缺少 Host 时使用本配置。
    /// </summary>
    public string ServerBaseUrl { get; set; } = "http://localhost:5080";

    /// <summary>试用期天数（同时用于初始化/同步试用套餐）。</summary>
    public int TrialDays { get; set; } = 3;

    /// <summary>激活会话超时时间（分钟）。</summary>
    public int SessionTimeoutMinutes { get; set; } = 30;

    /// <summary>
    /// 开发模式：跳过短信验证码校验（仍需走“获取验证码 → 填验证码”的流程）。
    /// </summary>
    public bool SmsDevMode { get; set; } = true;

    /// <summary>
    /// 商城内部接口密钥（配置节 Internal:Key，可用环境变量 Internal__Key 覆盖）。
    /// 为空时内部发放接口关闭，仅手动发放可用。
    /// </summary>
    public string InternalKey { get; set; } = "";
}
