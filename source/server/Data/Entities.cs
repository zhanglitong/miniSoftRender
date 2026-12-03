using System.ComponentModel.DataAnnotations;

namespace MiniSoftRender.LicenseServer.Data;

/// <summary>注册账号（以手机号唯一标识）。</summary>
public class Account
{
    public int Id { get; set; }

    [MaxLength(64)]
    public string UserName { get; set; } = "";

    [MaxLength(32)]
    public string Phone { get; set; } = "";

    public DateTime CreatedAt { get; set; }

    [MaxLength(256)]
    public string? Note { get; set; }

    public List<Device> Devices { get; set; } = new();
}

/// <summary>绑定到账号的设备（一台机器一条记录，HwId 由 licensecc identify_pc 生成）。</summary>
public class Device
{
    public int Id { get; set; }

    public int AccountId { get; set; }
    public Account? Account { get; set; }

    [MaxLength(64)]
    public string HwId { get; set; } = "";

    [MaxLength(128)]
    public string MachineName { get; set; } = "";

    [MaxLength(128)]
    public string OsVersion { get; set; } = "";

    public DateTime FirstSeenAt { get; set; }
    public DateTime LastSeenAt { get; set; }

    public List<License> Licenses { get; set; } = new();
}

/// <summary>套餐配置（可增删改，价格/时长/设备数可编辑）。</summary>
public class Plan
{
    public int Id { get; set; }

    /// <summary>套餐代码，写入 license 的 extra-data，客户端可据此识别档位。</summary>
    [MaxLength(32)]
    public string Code { get; set; } = "";

    [MaxLength(64)]
    public string Name { get; set; } = "";

    public decimal Price { get; set; }

    /// <summary>有效天数；试用套餐即试用期天数。</summary>
    public int Days { get; set; }

    /// <summary>允许绑定的设备数。</summary>
    public int MaxDevices { get; set; } = 1;

    public bool IsTrial { get; set; }
    public bool IsActive { get; set; } = true;

    /// <summary>排序，越小越靠前。</summary>
    public int SortOrder { get; set; }

    [MaxLength(256)]
    public string? Description { get; set; }
}

/// <summary>已签发的 license 记录（内容即下发给客户端的文件文本）。</summary>
public class License
{
    public int Id { get; set; }

    public int DeviceId { get; set; }
    public Device? Device { get; set; }

    public int? PlanId { get; set; }
    public Plan? Plan { get; set; }

    /// <summary>license 中的 extra-data（套餐代码）。</summary>
    [MaxLength(64)]
    public string ExtraData { get; set; } = "";

    public DateTime ValidFrom { get; set; }
    public DateTime ValidTo { get; set; }

    public DateTime IssuedAt { get; set; }

    public bool Revoked { get; set; }

    public string Content { get; set; } = "";
}

/// <summary>订单（当前支付为 Mock，点击“模拟支付成功”后置为 Paid）。</summary>
public class Order
{
    public int Id { get; set; }

    public int AccountId { get; set; }
    public Account? Account { get; set; }

    public int? DeviceId { get; set; }
    public Device? Device { get; set; }

    public int PlanId { get; set; }
    public Plan? Plan { get; set; }

    public decimal Amount { get; set; }

    /// <summary>subscribe / upgrade / renew</summary>
    [MaxLength(16)]
    public string Kind { get; set; } = "subscribe";

    /// <summary>pending / paid / cancelled</summary>
    [MaxLength(16)]
    public string Status { get; set; } = "pending";

    public DateTime CreatedAt { get; set; }
    public DateTime? PaidAt { get; set; }

    [MaxLength(64)]
    public string? PaymentRef { get; set; }

    public int? LicenseId { get; set; }
}

/// <summary>激活/订阅会话：客户端创建，浏览器完成，客户端轮询取回 license。</summary>
public class ActivationSession
{
    public int Id { get; set; }

    [MaxLength(16)]
    public string Code { get; set; } = "";

    [MaxLength(64)]
    public string HwId { get; set; } = "";

    [MaxLength(128)]
    public string MachineName { get; set; } = "";

    /// <summary>activate / subscribe / upgrade</summary>
    [MaxLength(16)]
    public string Kind { get; set; } = "activate";

    /// <summary>pending / approved / failed / expired</summary>
    [MaxLength(16)]
    public string Status { get; set; } = "pending";

    public int? LicenseId { get; set; }

    public DateTime CreatedAt { get; set; }
    public DateTime ExpiresAt { get; set; }
}

/// <summary>
/// 商城订单兑换码：数据商品支付成功后由商城调用内部接口创建，
/// 用户在激活页兑换时按当前设备的 HwId 签发 license。
/// </summary>
public class Voucher
{
    public int Id { get; set; }

    /// <summary>兑换码，无歧义字符集，一次可兑一台机器。</summary>
    [MaxLength(32)]
    public string Code { get; set; } = "";

    /// <summary>来源订单号（商城订单号），唯一，用于接口幂等。</summary>
    [MaxLength(64)]
    public string OrderRef { get; set; } = "";

    /// <summary>下单手机号，兑换时用于匹配账号。</summary>
    [MaxLength(32)]
    public string Phone { get; set; } = "";

    /// <summary>下单人 / 公司，写入账号备注。</summary>
    [MaxLength(128)]
    public string Customer { get; set; } = "";

    /// <summary>绑定的账号，兑换时设备直接挂到该账号下。</summary>
    public int? AccountId { get; set; }
    public Account? Account { get; set; }

    /// <summary>授权天数。</summary>
    public int Days { get; set; }

    /// <summary>写入 license 的套餐代码（extra-data）。</summary>
    [MaxLength(32)]
    public string PlanCode { get; set; } = "data";

    /// <summary>写入 license 的模块代码，逗号分隔。</summary>
    [MaxLength(128)]
    public string Modules { get; set; } = "";

    /// <summary>可兑换次数，默认 1；团队采购可大于 1。</summary>
    public int MaxUses { get; set; } = 1;

    public int UsedCount { get; set; }

    /// <summary>pending / used / revoked</summary>
    [MaxLength(16)]
    public string Status { get; set; } = "pending";

    public DateTime CreatedAt { get; set; }
    public DateTime ExpiresAt { get; set; }
    public DateTime? UsedAt { get; set; }

    /// <summary>首次兑换的设备标识，便于排查与防重复领取。</summary>
    [MaxLength(64)]
    public string? UsedHwId { get; set; }
}

/// <summary>短信验证码（开发版本跳过校验，仅走流程）。</summary>
public class SmsCode
{
    public int Id { get; set; }

    [MaxLength(32)]
    public string Phone { get; set; } = "";

    [MaxLength(8)]
    public string Code { get; set; } = "";

    public DateTime CreatedAt { get; set; }
    public DateTime ExpiresAt { get; set; }
    public bool Used { get; set; }
}

/// <summary>后台操作审计日志。</summary>
public class AuditLog
{
    public int Id { get; set; }
    public DateTime At { get; set; }

    [MaxLength(32)]
    public string Category { get; set; } = "";

    [MaxLength(512)]
    public string Message { get; set; } = "";

    [MaxLength(64)]
    public string? Ref { get; set; }
}

/// <summary>后台管理员账号（密码为 PBKDF2 哈希，不存明文）。</summary>
public class AdminUser
{
    public int Id { get; set; }

    [MaxLength(64)]
    public string UserName { get; set; } = "";

    [MaxLength(256)]
    public string PasswordHash { get; set; } = "";

    public DateTime CreatedAt { get; set; }

    public DateTime? PasswordChangedAt { get; set; }
}

/// <summary>授权模块（最小授权单元）：套餐勾选后写入 license 的 modules 字段。</summary>
public class Module
{
    public int Id { get; set; }

    /// <summary>模块代码，写入 license（逗号分隔），仅允许字母/数字/下划线/短横线。</summary>
    [MaxLength(32)]
    public string Code { get; set; } = "";

    [MaxLength(64)]
    public string Name { get; set; } = "";

    [MaxLength(256)]
    public string? Description { get; set; }

    public bool IsActive { get; set; } = true;

    /// <summary>排序，越小越靠前。</summary>
    public int SortOrder { get; set; }
}

/// <summary>套餐与模块的多对多关联。</summary>
public class PlanModule
{
    public int PlanId { get; set; }
    public Plan? Plan { get; set; }

    public int ModuleId { get; set; }
    public Module? Module { get; set; }
}
