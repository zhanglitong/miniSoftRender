using Microsoft.AspNetCore.Authentication.Cookies;
using Microsoft.AspNetCore.Identity;
using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer;
using MiniSoftRender.LicenseServer.Api;
using MiniSoftRender.LicenseServer.Components;
using MiniSoftRender.LicenseServer.Data;
using MiniSoftRender.LicenseServer.Services;

var builder = WebApplication.CreateBuilder(args);

// 业务配置：License 节（路径/试用天数/服务地址）
var options = builder.Configuration.GetSection("License").Get<LicenseServerOptions>() ?? new LicenseServerOptions();
options.SmsDevMode = builder.Configuration.GetValue("Sms:DevMode", options.SmsDevMode);
options.InternalKey = builder.Configuration.GetValue<string>("Internal:Key") ?? options.InternalKey;
builder.Services.AddSingleton(options);

var dbPath = ResolvePath(builder.Environment.ContentRootPath, options.DatabasePath);
Directory.CreateDirectory(Path.GetDirectoryName(dbPath)!);

var keyPath = ResolvePath(builder.Environment.ContentRootPath, options.PrivateKeyPath);
builder.Services.AddDbContextFactory<AppDbContext>(o => o.UseSqlite($"Data Source={dbPath}"));
builder.Services.AddSingleton(_ => new LicenseSigner(keyPath));
builder.Services.AddScoped<SmsService>();
builder.Services.AddScoped<PaymentService>();

// 后台管理登录：Cookie 认证（默认管理员 admin / P@ssw0rd，可在后台修改密码）
builder.Services.AddAuthentication(CookieAuthenticationDefaults.AuthenticationScheme)
    .AddCookie(o =>
    {
        o.Cookie.Name = "miniSoftRender.admin";
        o.Cookie.HttpOnly = true;
        o.Cookie.SameSite = SameSiteMode.Lax;
        o.LoginPath = "/admin/login";
        o.AccessDeniedPath = "/admin/login";
        o.ExpireTimeSpan = TimeSpan.FromHours(8);
        o.SlidingExpiration = true;
    });
builder.Services.AddAuthorization();
builder.Services.AddCascadingAuthenticationState();
builder.Services.AddSingleton<IPasswordHasher<AdminUser>, PasswordHasher<AdminUser>>();

builder.Services.AddRazorComponents().AddInteractiveServerComponents();

var app = builder.Build();

await DbSeeder.InitializeAsync(app.Services, options, app.Logger);

app.UseStaticFiles();
app.UseAuthentication();
app.UseAuthorization();
app.UseAntiforgery();

app.MapRazorComponents<App>().AddInteractiveServerRenderMode();
ActivationApi.Map(app);
VoucherApi.Map(app);
AdminAuthApi.Map(app);

app.Logger.LogInformation("license 服务已启动：监听 {Urls}，数据库：{Db}，开发模式（跳过短信校验）：{Dev}",
    app.Configuration["Urls"] ?? "(默认)", dbPath, options.SmsDevMode);

app.Run();

// 配置中的相对路径以内容根目录（开发时为 server/，发布后为输出目录）为基准
static string ResolvePath(string baseDir, string relative) =>
    Path.IsPathRooted(relative) ? relative : Path.Combine(baseDir, relative);
