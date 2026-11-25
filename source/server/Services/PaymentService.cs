using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer.Data;

namespace MiniSoftRender.LicenseServer.Services;

/// <summary>
/// 支付服务（Mock）。确认支付后按订单对应的设备/套餐签发 license。
/// 真实支付只需替换 ConfirmAsync 的触发方式（支付回调调用同一个 ConfirmAsync）。
/// </summary>
public sealed class PaymentService
{
    private readonly IDbContextFactory<AppDbContext> _factory;
    private readonly LicenseSigner _signer;
    private readonly ILogger<PaymentService> _logger;

    public PaymentService(IDbContextFactory<AppDbContext> factory, LicenseSigner signer, ILogger<PaymentService> logger)
    {
        _factory = factory;
        _signer = signer;
        _logger = logger;
    }

    public async Task<(bool Ok, string Message, License? License)> ConfirmAsync(int orderId)
    {
        await using var db = await _factory.CreateDbContextAsync();
        var order = await db.Orders
            .Include(x => x.Device)
            .Include(x => x.Plan)
            .FirstOrDefaultAsync(x => x.Id == orderId);
        if (order is null)
        {
            return (false, "订单不存在", null);
        }
        if (order.Status == "paid")
        {
            return (false, "订单已支付", null);
        }
        if (order.Device is null || order.Plan is null)
        {
            return (false, "订单缺少设备或套餐信息", null);
        }

        var now = DateTime.Now;
        order.Status = "paid";
        order.PaidAt = now;
        order.PaymentRef = "MOCK-" + Guid.NewGuid().ToString("N")[..12];

        var license = LicenseIssuer.Issue(db, _signer, order.Device, order.Plan, now);
        AuditLogWriter.Log(db, "order", $"订单 #{order.Id} 支付成功（{order.Plan.Name}，{order.Amount:0.##} 元）", order.Device.HwId);
        await db.SaveChangesAsync();

        order.LicenseId = license.Id;
        await db.SaveChangesAsync();

        _logger.LogInformation("订单 {OrderId} 已支付，license {LicenseId} 已签发", order.Id, license.Id);
        return (true, "支付成功，license 已下发", license);
    }
}
