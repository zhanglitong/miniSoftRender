using System.Text;
using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer.Data;
using MiniSoftRender.LicenseServer.Services;

namespace MiniSoftRender.LicenseServer.Api;

/// <summary>
/// 客户端（license.launcher）使用的内部 API。
///
/// 为了便于 C++ 客户端解析，全部使用 text/plain 的简单行协议：
///   POST /api/session/start  （x-www-form-urlencoded: hwid, machine, os, kind）
///       CODE=xxxx
///       KIND=activate|subscribe|upgrade
///       URL=http://host/activate?code=xxxx
///       EXPIRES=1800
///   GET /api/session/status?code=xxxx
///       STATUS=pending|approved|expired|failed
///       KIND=activate
///       LICENSE_BEGIN
///       [MINISOFTRENDER]
///       ...
///       LICENSE_END
///   GET /api/session/wait?code=xxxx&timeout=60
///       长轮询：挂起到会话不再是 pending 或超时（timeout 5~120 秒），返回内容同 status
///   GET /api/license/latest?hwid=xxxx
///       LICENSE_BEGIN ... LICENSE_END（该校验失败/无记录时返回 ERROR=...）
/// </summary>
public static class ActivationApi
{
    public static void Map(WebApplication app)
    {
        app.MapGet("/api/health", () => Text($"OK=1\nTIME={DateTime.Now:yyyy-MM-dd HH:mm:ss}\n"));

        app.MapPost("/api/session/start", async (HttpRequest request, IDbContextFactory<AppDbContext> factory,
            LicenseServerOptions options) =>
        {
            var form = await request.ReadFormAsync();
            var hwid = (form["hwid"].ToString() ?? "").Trim();
            var machine = (form["machine"].ToString() ?? "").Trim();
            var os = (form["os"].ToString() ?? "").Trim();
            var requestedKind = (form["kind"].ToString() ?? "").Trim().ToLowerInvariant();

            if (hwid.Length < 6)
            {
                return Text("ERROR=hwid 无效\n");
            }

            await using var db = await factory.CreateDbContextAsync();
            var device = await db.Devices.FirstOrDefaultAsync(x => x.HwId == hwid);
            var kind = device is null
                ? "activate"
                : (requestedKind == "upgrade" ? "upgrade" : "subscribe");

            var session = new ActivationSession
            {
                Code = await NewUniqueCodeAsync(db),
                HwId = hwid,
                MachineName = machine,
                Kind = kind,
                Status = "pending",
                CreatedAt = DateTime.Now,
                ExpiresAt = DateTime.Now.AddMinutes(options.SessionTimeoutMinutes),
            };
            db.ActivationSessions.Add(session);
            AuditLogWriter.Log(db, "session", $"创建设备会话（{kind}）", hwid);
            await db.SaveChangesAsync();

            var path = kind == "activate" ? "activate" : "subscribe";
            // 用客户端实际访问的地址拼链接：IPv4/IPv6 字面量、域名都可直接生效；
            // IPv6 的 Host 形如 [::1]:5080，浏览器可直接打开。
            var baseUrl = request.Host.HasValue
                ? $"{request.Scheme}://{request.Host}"
                : options.ServerBaseUrl;
            var url = $"{baseUrl.TrimEnd('/')}/{path}?code={session.Code}";
            var sb = new StringBuilder();
            sb.Append("CODE=").Append(session.Code).Append('\n');
            sb.Append("KIND=").Append(kind).Append('\n');
            sb.Append("URL=").Append(url).Append('\n');
            sb.Append("EXPIRES=").Append((int)(session.ExpiresAt - DateTime.Now).TotalSeconds).Append('\n');
            return Text(sb.ToString());
        });

        app.MapGet("/api/session/status", async (string code, IDbContextFactory<AppDbContext> factory) =>
            Text(await BuildSessionStatusAsync(factory, code)));

        // 长轮询：客户端只发一次请求，服务端在会话状态变化时立即返回，减少无效轮询。
        app.MapGet("/api/session/wait", async (string code, int? timeout,
            IDbContextFactory<AppDbContext> factory, CancellationToken ct) =>
        {
            var seconds = Math.Clamp(timeout ?? 60, 5, 120);
            var deadline = DateTime.UtcNow.AddSeconds(seconds);
            while (true)
            {
                var body = await BuildSessionStatusAsync(factory, code);
                if (!body.StartsWith("STATUS=pending", StringComparison.Ordinal))
                {
                    return Text(body);
                }
                if (DateTime.UtcNow >= deadline)
                {
                    return Text(body);
                }
                try
                {
                    await Task.Delay(500, ct);
                }
                catch (OperationCanceledException)
                {
                    return Text(body);
                }
            }
        });

        app.MapGet("/api/license/latest", async (string hwid, IDbContextFactory<AppDbContext> factory) =>
        {
            await using var db = await factory.CreateDbContextAsync();
            var device = await db.Devices.FirstOrDefaultAsync(x => x.HwId == hwid);
            if (device is null)
            {
                return Text("ERROR=设备未注册\n");
            }
            var license = await db.Licenses
                .Where(x => x.DeviceId == device.Id && !x.Revoked)
                .OrderByDescending(x => x.ValidTo)
                .FirstOrDefaultAsync();
            if (license is null)
            {
                return Text("ERROR=无 license 记录\n");
            }
            return Text($"LICENSE_BEGIN\n{license.Content}LICENSE_END\n");
        });
    }

    /// <summary>读取会话状态并拼装成行协议（status/wait 共用）。</summary>
    private static async Task<string> BuildSessionStatusAsync(IDbContextFactory<AppDbContext> factory, string code)
    {
        await using var db = await factory.CreateDbContextAsync();
        var session = await db.ActivationSessions.FirstOrDefaultAsync(x => x.Code == code);
        if (session is null)
        {
            return "ERROR=会话不存在\n";
        }

        if (session.Status == "pending" && session.ExpiresAt <= DateTime.Now)
        {
            session.Status = "expired";
            await db.SaveChangesAsync();
        }

        string? license = null;
        if (session.Status == "approved" && session.LicenseId is not null)
        {
            license = await db.Licenses.Where(x => x.Id == session.LicenseId)
                .Select(x => x.Content).FirstOrDefaultAsync();
            var device = await db.Devices.FirstOrDefaultAsync(x => x.HwId == session.HwId);
            if (device is not null)
            {
                device.LastSeenAt = DateTime.Now;
                await db.SaveChangesAsync();
            }
        }

        var sb = new StringBuilder();
        sb.Append("STATUS=").Append(session.Status).Append('\n');
        sb.Append("KIND=").Append(session.Kind).Append('\n');
        if (!string.IsNullOrEmpty(license))
        {
            sb.Append("LICENSE_BEGIN\n").Append(license).Append("LICENSE_END\n");
        }
        return sb.ToString();
    }

    private static IResult Text(string body) =>
        Results.Text(body, "text/plain", Encoding.UTF8);

    private const string CodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

    private static async Task<string> NewUniqueCodeAsync(AppDbContext db)
    {
        for (var attempt = 0; attempt < 16; attempt++)
        {
            var chars = new char[8];
            for (var i = 0; i < chars.Length; i++)
            {
                chars[i] = CodeAlphabet[Random.Shared.Next(CodeAlphabet.Length)];
            }
            var code = new string(chars);
            if (!await db.ActivationSessions.AnyAsync(x => x.Code == code))
            {
                return code;
            }
        }
        return Guid.NewGuid().ToString("N")[..12].ToUpperInvariant();
    }
}
