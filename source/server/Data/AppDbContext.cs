using Microsoft.EntityFrameworkCore;

namespace MiniSoftRender.LicenseServer.Data;

public class AppDbContext : DbContext
{
    public AppDbContext(DbContextOptions<AppDbContext> options) : base(options) { }

    public DbSet<Account> Accounts => Set<Account>();
    public DbSet<Device> Devices => Set<Device>();
    public DbSet<Plan> Plans => Set<Plan>();
    public DbSet<License> Licenses => Set<License>();
    public DbSet<Order> Orders => Set<Order>();
    public DbSet<ActivationSession> ActivationSessions => Set<ActivationSession>();
    public DbSet<Voucher> Vouchers => Set<Voucher>();
    public DbSet<SmsCode> SmsCodes => Set<SmsCode>();
    public DbSet<AuditLog> AuditLogs => Set<AuditLog>();
    public DbSet<AdminUser> AdminUsers => Set<AdminUser>();
    public DbSet<Module> Modules => Set<Module>();
    public DbSet<PlanModule> PlanModules => Set<PlanModule>();

    protected override void OnModelCreating(ModelBuilder b)
    {
        b.Entity<Account>().HasIndex(x => x.Phone).IsUnique();
        b.Entity<Plan>().HasIndex(x => x.Code).IsUnique();
        b.Entity<Device>().HasIndex(x => x.HwId).IsUnique();
        b.Entity<ActivationSession>().HasIndex(x => x.Code).IsUnique();
        b.Entity<Voucher>().HasIndex(x => x.Code).IsUnique();
        b.Entity<Voucher>().HasIndex(x => x.OrderRef).IsUnique();
        b.Entity<Voucher>().HasOne(x => x.Account).WithMany()
            .HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.SetNull);
        b.Entity<AdminUser>().HasIndex(x => x.UserName).IsUnique();
        b.Entity<Module>().HasIndex(x => x.Code).IsUnique();

        b.Entity<PlanModule>().HasKey(x => new { x.PlanId, x.ModuleId });
        b.Entity<PlanModule>().HasOne(x => x.Plan).WithMany()
            .HasForeignKey(x => x.PlanId).OnDelete(DeleteBehavior.Cascade);
        b.Entity<PlanModule>().HasOne(x => x.Module).WithMany()
            .HasForeignKey(x => x.ModuleId).OnDelete(DeleteBehavior.Cascade);

        b.Entity<Account>().HasMany(x => x.Devices).WithOne(x => x.Account!)
            .HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.Cascade);

        b.Entity<Device>().HasMany(x => x.Licenses).WithOne(x => x.Device!)
            .HasForeignKey(x => x.DeviceId).OnDelete(DeleteBehavior.Cascade);

        b.Entity<License>().HasOne(x => x.Plan).WithMany()
            .HasForeignKey(x => x.PlanId).OnDelete(DeleteBehavior.SetNull);

        b.Entity<Order>().HasOne(x => x.Account).WithMany()
            .HasForeignKey(x => x.AccountId).OnDelete(DeleteBehavior.Cascade);
        b.Entity<Order>().HasOne(x => x.Plan).WithMany()
            .HasForeignKey(x => x.PlanId).OnDelete(DeleteBehavior.Restrict);
        b.Entity<Order>().HasOne(x => x.Device).WithMany()
            .HasForeignKey(x => x.DeviceId).OnDelete(DeleteBehavior.SetNull);
    }
}
