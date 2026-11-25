using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer.Data;

namespace MiniSoftRender.LicenseServer.Services;

/// <summary>短信验证码服务。当前为 Mock：验证码只写库并输出到控制台，开发模式直接放行。</summary>
public sealed class SmsService
{
    private readonly IDbContextFactory<AppDbContext> _factory;
    private readonly LicenseServerOptions _options;
    private readonly ILogger<SmsService> _logger;

    public SmsService(IDbContextFactory<AppDbContext> factory, LicenseServerOptions options, ILogger<SmsService> logger)
    {
        _factory = factory;
        _options = options;
        _logger = logger;
    }

    /// <summary>生成并“发送”验证码；开发模式返回明文以便页面展示。</summary>
    public async Task<string> SendAsync(string phone)
    {
        var code = Random.Shared.Next(100000, 999999).ToString();
        await using var db = await _factory.CreateDbContextAsync();
        db.SmsCodes.Add(new SmsCode
        {
            Phone = phone,
            Code = code,
            CreatedAt = DateTime.Now,
            ExpiresAt = DateTime.Now.AddMinutes(5),
        });
        await db.SaveChangesAsync();

        // TODO: 接入真实短信网关（阿里云/腾讯云），未接入前仅记录日志
        _logger.LogInformation("SMS -> {Phone}: {Code}", phone, code);
        return _options.SmsDevMode ? code : "";
    }

    /// <summary>校验验证码；开发模式跳过校验（流程仍保留）。</summary>
    public async Task<bool> VerifyAsync(string? phone, string? code)
    {
        if (_options.SmsDevMode)
        {
            return true;
        }
        if (string.IsNullOrWhiteSpace(phone) || string.IsNullOrWhiteSpace(code))
        {
            return false;
        }

        await using var db = await _factory.CreateDbContextAsync();
        var now = DateTime.Now;
        var record = await db.SmsCodes
            .Where(x => x.Phone == phone && !x.Used && x.ExpiresAt > now)
            .OrderByDescending(x => x.CreatedAt)
            .FirstOrDefaultAsync();
        if (record is null || record.Code != code)
        {
            return false;
        }
        record.Used = true;
        await db.SaveChangesAsync();
        return true;
    }
}
