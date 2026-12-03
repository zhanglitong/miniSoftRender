using MiniSoftRender.LicenseServer.Data;

namespace MiniSoftRender.LicenseServer.Services;

/// <summary>license 签发规则：有效期 = max(今天, 现有有效 license 到期日) + 套餐天数。</summary>
public static class LicenseIssuer
{
    public static License Issue(AppDbContext db, LicenseSigner signer, Device device, Plan plan, DateTime now,
        DateTime? inheritedValidTo = null)
    {
        var today = now.Date;
        var latest = db.Licenses
            .Where(l => l.DeviceId == device.Id && !l.Revoked && l.ValidTo >= today)
            .OrderByDescending(l => l.ValidTo)
            .FirstOrDefault();

        DateTime validTo;
        if (inheritedValidTo is not null)
        {
            // 账号已有有效授权时新增设备：继承账号当前到期日，不额外赠送时长
            validTo = inheritedValidTo.Value.Date;
        }
        else
        {
            // 试用不叠加；付费套餐续费/升级在剩余有效期之后顺延
            var baseDate = plan.IsTrial || latest is null ? today : latest.ValidTo.Date;
            validTo = baseDate.AddDays(plan.Days);
        }

        // 套餐当前包含且启用的模块，写入 license 并参与签名
        var moduleCodes = (from pm in db.PlanModules
                           join m in db.Modules on pm.ModuleId equals m.Id
                           where pm.PlanId == plan.Id && m.IsActive
                           orderby m.SortOrder, m.Code
                           select m.Code).ToList();

        var content = signer.CreateLicense(device.HwId, plan.Code, today, validTo, moduleCodes);
        var license = new License
        {
            DeviceId = device.Id,
            PlanId = plan.Id,
            ExtraData = plan.Code,
            ValidFrom = today,
            ValidTo = validTo,
            IssuedAt = now,
            Content = content,
        };
        db.Licenses.Add(license);
        return license;
    }

    /// <summary>
    /// 按商城兑换码签发：有效期 = max(今天, 现有有效 license 到期日) + 天数，
    /// 套餐代码与模块直接来自兑换码，不依赖 Plans 表。
    /// </summary>
    public static License IssueForVoucher(AppDbContext db, LicenseSigner signer, Device device, DateTime now,
        int days, string extraData, IEnumerable<string>? modules)
    {
        var today = now.Date;
        var latest = db.Licenses
            .Where(l => l.DeviceId == device.Id && !l.Revoked && l.ValidTo >= today)
            .OrderByDescending(l => l.ValidTo)
            .FirstOrDefault();

        var baseDate = latest is null ? today : latest.ValidTo.Date;
        var validTo = baseDate.AddDays(days <= 0 ? 1 : days);

        var content = signer.CreateLicense(device.HwId, extraData, today, validTo, modules);
        var license = new License
        {
            DeviceId = device.Id,
            PlanId = null,
            ExtraData = extraData,
            ValidFrom = today,
            ValidTo = validTo,
            IssuedAt = now,
            Content = content,
        };
        db.Licenses.Add(license);
        return license;
    }
}

/// <summary>后台审计日志。</summary>
public static class AuditLogWriter
{
    public static void Log(AppDbContext db, string category, string message, string? reference = null)
    {
        db.AuditLogs.Add(new AuditLog
        {
            At = DateTime.Now,
            Category = category,
            Message = message,
            Ref = reference,
        });
    }
}
