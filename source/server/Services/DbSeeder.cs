using Microsoft.AspNetCore.Identity;
using Microsoft.EntityFrameworkCore;
using MiniSoftRender.LicenseServer.Data;

namespace MiniSoftRender.LicenseServer.Services;

/// <summary>建库与初始套餐数据。</summary>
public static class DbSeeder
{
    public static async Task InitializeAsync(IServiceProvider services, LicenseServerOptions options, ILogger logger)
    {
        var factory = services.GetRequiredService<IDbContextFactory<AppDbContext>>();
        await using var db = await factory.CreateDbContextAsync();
        await db.Database.EnsureCreatedAsync();

        // EnsureCreated 不会给已存在的库补建新表，这里为旧库补建管理员表（幂等）
        await db.Database.ExecuteSqlRawAsync("""
            CREATE TABLE IF NOT EXISTS "AdminUsers" (
                "Id" INTEGER NOT NULL CONSTRAINT "PK_AdminUsers" PRIMARY KEY AUTOINCREMENT,
                "UserName" TEXT NOT NULL,
                "PasswordHash" TEXT NOT NULL,
                "CreatedAt" TEXT NOT NULL,
                "PasswordChangedAt" TEXT NULL
            );
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE UNIQUE INDEX IF NOT EXISTS "IX_AdminUsers_UserName" ON "AdminUsers" ("UserName");
            """);

        // 已有库补建模块表与套餐-模块关联表（幂等）
        await db.Database.ExecuteSqlRawAsync("""
            CREATE TABLE IF NOT EXISTS "Modules" (
                "Id" INTEGER NOT NULL CONSTRAINT "PK_Modules" PRIMARY KEY AUTOINCREMENT,
                "Code" TEXT NOT NULL,
                "Name" TEXT NOT NULL,
                "Description" TEXT NULL,
                "IsActive" INTEGER NOT NULL,
                "SortOrder" INTEGER NOT NULL
            );
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE UNIQUE INDEX IF NOT EXISTS "IX_Modules_Code" ON "Modules" ("Code");
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE TABLE IF NOT EXISTS "PlanModules" (
                "PlanId" INTEGER NOT NULL,
                "ModuleId" INTEGER NOT NULL,
                CONSTRAINT "PK_PlanModules" PRIMARY KEY ("PlanId", "ModuleId"),
                CONSTRAINT "FK_PlanModules_Plans_PlanId" FOREIGN KEY ("PlanId") REFERENCES "Plans" ("Id") ON DELETE CASCADE,
                CONSTRAINT "FK_PlanModules_Modules_ModuleId" FOREIGN KEY ("ModuleId") REFERENCES "Modules" ("Id") ON DELETE CASCADE
            );
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE INDEX IF NOT EXISTS "IX_PlanModules_ModuleId" ON "PlanModules" ("ModuleId");
            """);

        // 已有库补建兑换码表（幂等）
        await db.Database.ExecuteSqlRawAsync("""
            CREATE TABLE IF NOT EXISTS "Vouchers" (
                "Id" INTEGER NOT NULL CONSTRAINT "PK_Vouchers" PRIMARY KEY AUTOINCREMENT,
                "Code" TEXT NOT NULL,
                "OrderRef" TEXT NOT NULL,
                "Phone" TEXT NOT NULL,
                "Customer" TEXT NOT NULL,
                "AccountId" INTEGER NULL,
                "Days" INTEGER NOT NULL,
                "PlanCode" TEXT NOT NULL,
                "Modules" TEXT NOT NULL,
                "MaxUses" INTEGER NOT NULL,
                "UsedCount" INTEGER NOT NULL,
                "Status" TEXT NOT NULL,
                "CreatedAt" TEXT NOT NULL,
                "ExpiresAt" TEXT NOT NULL,
                "UsedAt" TEXT NULL,
                "UsedHwId" TEXT NULL,
                CONSTRAINT "FK_Vouchers_Accounts_AccountId" FOREIGN KEY ("AccountId") REFERENCES "Accounts" ("Id") ON DELETE SET NULL
            );
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE UNIQUE INDEX IF NOT EXISTS "IX_Vouchers_Code" ON "Vouchers" ("Code");
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE UNIQUE INDEX IF NOT EXISTS "IX_Vouchers_OrderRef" ON "Vouchers" ("OrderRef");
            """);
        await db.Database.ExecuteSqlRawAsync("""
            CREATE INDEX IF NOT EXISTS "IX_Vouchers_AccountId" ON "Vouchers" ("AccountId");
            """);

        var changed = false;

        var trial = await db.Plans.FirstOrDefaultAsync(x => x.IsTrial);
        if (trial is null)
        {
            db.Plans.Add(new Plan
            {
                Code = "trial",
                Name = "试用版",
                Price = 0,
                Days = options.TrialDays,
                MaxDevices = 1,
                IsTrial = true,
                IsActive = true,
                SortOrder = 0,
                Description = $"注册即自动下发，试用 {options.TrialDays} 天",
            });
            changed = true;
        }
        else if (trial.Days != options.TrialDays)
        {
            // appsettings 中的试用天数变更后同步到试用套餐
            trial.Days = options.TrialDays;
            trial.Description = $"注册即自动下发，试用 {options.TrialDays} 天";
            changed = true;
        }

        if (!await db.Plans.AnyAsync(x => !x.IsTrial))
        {
            db.Plans.AddRange(
                new Plan
                {
                    Code = "monthly", Name = "月付版", Price = 99, Days = 30, MaxDevices = 1,
                    IsActive = true, SortOrder = 10, Description = "适合个人短期使用，1 台设备",
                },
                new Plan
                {
                    Code = "yearly", Name = "年付版", Price = 899, Days = 365, MaxDevices = 1,
                    IsActive = true, SortOrder = 20, Description = "个人年度授权，1 台设备",
                },
                new Plan
                {
                    Code = "team", Name = "团队版", Price = 2999, Days = 365, MaxDevices = 5,
                    IsActive = true, SortOrder = 30, Description = "团队授权，最多 5 台设备",
                });
            changed = true;
        }

        // 默认模块：基础模块，并挂到所有已有套餐（仅首次初始化）
        if (!await db.Modules.AnyAsync())
        {
            var core = new Module
            {
                Code = "core",
                Name = "基础模块",
                Description = "核心授权模块，包含基础功能",
                IsActive = true,
                SortOrder = 0,
            };
            db.Modules.Add(core);
            // 先保存，确保新库中的套餐和模块都拿到 Id
            await db.SaveChangesAsync();

            var planIds = await db.Plans.Select(x => x.Id).ToListAsync();
            foreach (var planId in planIds)
            {
                db.PlanModules.Add(new PlanModule { PlanId = planId, ModuleId = core.Id });
            }
            changed = true;
        }

        // 默认管理员：用户名 admin，初始密码 P@ssw0rd（登录后可在后台修改）
        var hasher = services.GetRequiredService<IPasswordHasher<AdminUser>>();
        if (!await db.AdminUsers.AnyAsync(x => x.UserName == "admin"))
        {
            var admin = new AdminUser { UserName = "admin", CreatedAt = DateTime.Now };
            admin.PasswordHash = hasher.HashPassword(admin, "P@ssw0rd");
            db.AdminUsers.Add(admin);
            changed = true;
            logger.LogInformation("已创建默认管理员 admin（初始密码 P@ssw0rd），请登录后台后修改密码");
        }

        if (changed)
        {
            await db.SaveChangesAsync();
            logger.LogInformation("初始数据已写入");
        }
    }
}
