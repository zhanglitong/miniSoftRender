using System.Security.Claims;
using Microsoft.AspNetCore.Authentication;
using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.Identity;
using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer.Data;
using MiniSoftRender.LicenseServer.Services;

namespace MiniSoftRender.LicenseServer.Api;

/// <summary>
/// 后台管理登录/登出（Cookie 认证）。页面为普通表单 POST，成功后重定向回后台页面。
/// </summary>
public static class AdminAuthApi
{
    public static void Map(WebApplication app)
    {
        // 注意：路径不能与 Blazor 页面 /admin/login 相同，否则 POST 会出现端点歧义
        app.MapPost("/admin/login/submit", async (HttpRequest request, IDbContextFactory<AppDbContext> factory,
            IPasswordHasher<AdminUser> hasher) =>
        {
            var form = await request.ReadFormAsync();
            var userName = (form["username"].ToString() ?? "").Trim();
            var password = form["password"].ToString() ?? "";
            var returnUrl = NormalizeReturnUrl(form["returnUrl"].ToString());

            await using var db = await factory.CreateDbContextAsync();
            var admin = await db.AdminUsers.FirstOrDefaultAsync(x => x.UserName == userName);
            if (admin is null ||
                hasher.VerifyHashedPassword(admin, admin.PasswordHash, password) == PasswordVerificationResult.Failed)
            {
                return Results.Redirect($"/admin/login?error=1&returnUrl={Uri.EscapeDataString(returnUrl)}");
            }

            var identity = new ClaimsIdentity(new[]
            {
                new Claim(ClaimTypes.Name, admin.UserName),
                new Claim(ClaimTypes.Role, "admin"),
            }, CookieAuthenticationDefaults.AuthenticationScheme);

            await request.HttpContext.SignInAsync(CookieAuthenticationDefaults.AuthenticationScheme,
                new ClaimsPrincipal(identity), new AuthenticationProperties { IsPersistent = false });

            AuditLogWriter.Log(db, "admin", "管理员登录成功", admin.UserName);
            await db.SaveChangesAsync();

            return Results.Redirect(returnUrl);
        });

        app.MapPost("/admin/logout", async (HttpContext http) =>
        {
            await http.SignOutAsync(CookieAuthenticationDefaults.AuthenticationScheme);
            return Results.Redirect("/admin/login");
        });
    }

    /// <summary>只允许站内相对路径，避免登录后被重定向到外部站点。</summary>
    private static string NormalizeReturnUrl(string? returnUrl)
    {
        if (string.IsNullOrWhiteSpace(returnUrl) ||
            !returnUrl.StartsWith('/') ||
            returnUrl.StartsWith("//") ||
            returnUrl.Contains('\\'))
        {
            return "/admin";
        }
        return returnUrl;
    }
}
