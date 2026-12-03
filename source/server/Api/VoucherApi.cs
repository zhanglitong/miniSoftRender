using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer.Data;
using MiniSoftRender.LicenseServer.Services;

namespace MiniSoftRender.LicenseServer.Api;

/// <summary>
/// 商城内部接口：数据商品支付成功后按订单发放授权兑换码。
///
/// 鉴权：请求头
///   X-Internal-Timestamp   Unix 秒（与服务端相差不超过 5 分钟）
///   X-Internal-Signature   hex(HMAC-SHA256(InternalKey, timestamp + "\n" + body))
///
/// 接口：
///   POST /api/internal/vouchers   JSON 发放（按 orderId 幂等，重复调用返回同一兑换码）
///   GET  /api/internal/vouchers?orderId=xxx   查询已发放的兑换码
/// </summary>
public static class VoucherApi
{
    /// <summary>兑换码字符集：去掉 0/O/1/I 等易混字符。</summary>
    private const string CodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

    private static readonly JsonSerializerOptions JsonOptions = new() { PropertyNameCaseInsensitive = true };

    /// <summary>发放请求体（商城侧字段）。</summary>
    public sealed class IssueRequest
    {
        public string? OrderId { get; set; }
        public string? Phone { get; set; }
        public string? Customer { get; set; }
        public int Days { get; set; }
        public string? Modules { get; set; }
        public int? MaxUses { get; set; }
        public int? ExpireDays { get; set; }
        public string? PlanCode { get; set; }
    }

    public static void Map(WebApplication app)
    {
        app.MapPost("/api/internal/vouchers", async (HttpRequest request, IDbContextFactory<AppDbContext> factory,
            LicenseServerOptions options) =>
        {
            if (string.IsNullOrEmpty(options.InternalKey))
            {
                return Text("ERROR=内部接口未配置密钥\n", 503);
            }

            using var reader = new StreamReader(request.Body, Encoding.UTF8);
            var body = await reader.ReadToEndAsync();
            if (!Verify(options.InternalKey, request.Headers["X-Internal-Timestamp"].ToString(),
                    body, request.Headers["X-Internal-Signature"].ToString()))
            {
                return Text("ERROR=签名校验失败\n", 401);
            }

            IssueRequest? payload;
            try
            {
                payload = JsonSerializer.Deserialize<IssueRequest>(body, JsonOptions);
            }
            catch
            {
                return Text("ERROR=请求体格式错误\n", 400);
            }

            var orderId = (payload?.OrderId ?? "").Trim();
            var phone = (payload?.Phone ?? "").Trim();
            var days = payload?.Days ?? 0;
            if (orderId.Length < 4 || orderId.Length > 64)
            {
                return Text("ERROR=orderId 无效\n", 400);
            }
            if (phone.Length > 32)
            {
                return Text("ERROR=phone 无效\n", 400);
            }
            if (days < 1 || days > 36500)
            {
                return Text("ERROR=days 需在 1-36500 之间\n", 400);
            }

            await using var db = await factory.CreateDbContextAsync();

            // 同一订单重复调用（支付回调重试）直接返回已发放的兑换码
            var existing = await db.Vouchers.FirstOrDefaultAsync(x => x.OrderRef == orderId);
            if (existing is not null)
            {
                return Json(new
                {
                    code = existing.Code,
                    redeemUrl = RedeemUrl(request, options),
                    expiresAt = existing.ExpiresAt.ToString("yyyy-MM-dd HH:mm:ss"),
                    status = existing.Status,
                    reused = true,
                });
            }

            var account = string.IsNullOrWhiteSpace(phone)
                ? null
                : await db.Accounts.FirstOrDefaultAsync(x => x.Phone == phone);
            if (account is null)
            {
                account = new Account
                {
                    UserName = string.IsNullOrWhiteSpace(payload!.Customer) ? "数据客户" : payload.Customer!.Trim(),
                    // 手机号唯一索引非空：商城未提供手机号时用占位标识，兑换时按 AccountId 关联
                    Phone = string.IsNullOrWhiteSpace(phone) ? "UID-" + Guid.NewGuid().ToString("N")[..16] : phone,
                    Note = "商城订单 " + orderId,
                    CreatedAt = DateTime.Now,
                };
                db.Accounts.Add(account);
                await db.SaveChangesAsync();
            }
            else if (!string.IsNullOrWhiteSpace(payload!.Customer) && string.IsNullOrWhiteSpace(account.Note))
            {
                account.Note = "商城订单 " + orderId;
            }

            var maxUses = Math.Clamp(payload!.MaxUses ?? 1, 1, 50);
            var expireDays = Math.Clamp(payload.ExpireDays ?? 180, 1, 3650);
            var voucher = new Voucher
            {
                Code = await NewUniqueCodeAsync(db),
                OrderRef = orderId,
                Phone = phone,
                Customer = payload.Customer ?? "",
                AccountId = account.Id,
                Days = days,
                PlanCode = string.IsNullOrWhiteSpace(payload.PlanCode) ? "data" : payload.PlanCode!.Trim(),
                Modules = payload.Modules ?? "core",
                MaxUses = maxUses,
                UsedCount = 0,
                Status = "pending",
                CreatedAt = DateTime.Now,
                ExpiresAt = DateTime.Now.AddDays(expireDays),
            };
            db.Vouchers.Add(voucher);
            AuditLogWriter.Log(db, "voucher", $"订单 {orderId} 发放兑换码（{days} 天）", phone);
            await db.SaveChangesAsync();

            return Json(new
            {
                code = voucher.Code,
                redeemUrl = RedeemUrl(request, options),
                expiresAt = voucher.ExpiresAt.ToString("yyyy-MM-dd HH:mm:ss"),
                status = voucher.Status,
                reused = false,
            });
        });

        app.MapGet("/api/internal/vouchers", async (string orderId, HttpRequest request,
            IDbContextFactory<AppDbContext> factory, LicenseServerOptions options) =>
        {
            if (string.IsNullOrEmpty(options.InternalKey))
            {
                return Text("ERROR=内部接口未配置密钥\n", 503);
            }
            if (!Verify(options.InternalKey, request.Headers["X-Internal-Timestamp"].ToString(),
                    "", request.Headers["X-Internal-Signature"].ToString()))
            {
                return Text("ERROR=签名校验失败\n", 401);
            }

            await using var db = await factory.CreateDbContextAsync();
            var voucher = await db.Vouchers.AsNoTracking()
                .FirstOrDefaultAsync(x => x.OrderRef == (orderId ?? "").Trim());
            if (voucher is null)
            {
                return Text("ERROR=兑换码不存在\n", 404);
            }
            return Json(new
            {
                code = voucher.Code,
                redeemUrl = RedeemUrl(request, options),
                expiresAt = voucher.ExpiresAt.ToString("yyyy-MM-dd HH:mm:ss"),
                status = voucher.Status,
                reused = true,
            });
        });
    }

    /// <summary>兑换码兑换入口地址：优先取本次请求的 Host（经 Cloudflare 时为 https 域名）。</summary>
    private static string RedeemUrl(HttpRequest request, LicenseServerOptions options)
    {
        var baseUrl = request.Host.HasValue
            ? $"{request.Scheme}://{request.Host}"
            : options.ServerBaseUrl;
        return baseUrl.TrimEnd('/') + "/activate";
    }

    /// <summary>校验时间戳与 HMAC 签名，防止请求被伪造或重放。</summary>
    private static bool Verify(string key, string timestamp, string body, string signature)
    {
        if (!long.TryParse(timestamp, out var ts))
        {
            return false;
        }
        if (Math.Abs(DateTimeOffset.UtcNow.ToUnixTimeSeconds() - ts) > 300)
        {
            return false;
        }
        var expected = Sign(key, timestamp, body);
        var actual = (signature ?? "").Trim().ToLowerInvariant();
        return CryptographicOperations.FixedTimeEquals(
            Encoding.UTF8.GetBytes(expected), Encoding.UTF8.GetBytes(actual));
    }

    /// <summary>与商城约定一致的签名算法：hex(HMAC-SHA256(key, timestamp + "\n" + body))。</summary>
    public static string Sign(string key, string timestamp, string body)
    {
        using var hmac = new HMACSHA256(Encoding.UTF8.GetBytes(key));
        var hash = hmac.ComputeHash(Encoding.UTF8.GetBytes(timestamp + "\n" + body));
        return Convert.ToHexString(hash).ToLowerInvariant();
    }

    private static async Task<string> NewUniqueCodeAsync(AppDbContext db)
    {
        for (var attempt = 0; attempt < 16; attempt++)
        {
            var chars = new char[16];
            for (var i = 0; i < chars.Length; i++)
            {
                chars[i] = CodeAlphabet[Random.Shared.Next(CodeAlphabet.Length)];
            }
            var code = new string(chars);
            if (!await db.Vouchers.AnyAsync(x => x.Code == code))
            {
                return code;
            }
        }
        return Guid.NewGuid().ToString("N")[..16].ToUpperInvariant();
    }

    private static IResult Text(string body, int status) =>
        Results.Text(body, "text/plain", Encoding.UTF8, statusCode: status);

    private static IResult Json(object body) => Results.Json(body);
}
