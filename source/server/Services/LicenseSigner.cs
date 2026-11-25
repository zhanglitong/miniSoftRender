using System.Globalization;
using System.Security.Cryptography;
using System.Text;

namespace MiniSoftRender.LicenseServer.Services;

/// <summary>
/// license 签发器：复刻 licensecc 客户端 src/library/limits/limit_verifiers.cpp 的 printForSign
/// 与 src/library/os/windows/signature_verifier.cpp 的验签规则：
///   hash = SHA256(printForSign)
///   sig  = Base64(RSA_PKCS1_v1_5_SHA256(hash))
/// printForSign 的构造：产品名大写 + 按 key 升序（ordinal）拼接 trim(key)+trim(value)，排除 sig。
/// </summary>
public sealed class LicenseSigner
{
    /// <summary>license 段名 = LCC_PROJECT_NAME 大写（miniSoftRender）。</summary>
    public const string ProductSection = "MINISOFTRENDER";

    /// <summary>license 文件版本，客户端要求 &lt;= 210。</summary>
    private const string LicenseVersion = "200";

    private readonly RSA _rsa;

    public LicenseSigner(string privateKeyPemPath)
    {
        if (!File.Exists(privateKeyPemPath))
        {
            throw new FileNotFoundException("RSA 私钥不存在，无法签发 license", privateKeyPemPath);
        }
        _rsa = RSA.Create();
        _rsa.ImportFromPem(File.ReadAllText(privateKeyPemPath));
    }

    /// <summary>构造参与签名的完整文本（调试/测试可直接对比客户端日志）。</summary>
    public static string BuildPrintForSign(IReadOnlyDictionary<string, string> entries)
    {
        var sb = new StringBuilder(ProductSection);
        foreach (var kv in entries.OrderBy(x => x.Key, StringComparer.Ordinal))
        {
            if (kv.Key == "sig")
            {
                continue;
            }
            sb.Append(kv.Key.Trim()).Append(kv.Value.Trim());
        }
        return sb.ToString();
    }

    /// <summary>签发 license 文本。modules 为可选的授权模块代码列表，写入 modules 字段并参与签名。</summary>
    public string CreateLicense(string hwId, string extraData, DateTime validFrom, DateTime validTo,
        IEnumerable<string>? modules = null)
    {
        var moduleCodes = modules?
            .Where(x => !string.IsNullOrWhiteSpace(x))
            .Select(x => x.Trim())
            .Distinct(StringComparer.Ordinal)
            .ToList() ?? new List<string>();

        var entries = new SortedDictionary<string, string>(StringComparer.Ordinal)
        {
            ["client-signature"] = hwId,
            ["extra-data"] = extraData,
            ["lic_ver"] = LicenseVersion,
            ["valid-from"] = validFrom.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture),
            ["valid-to"] = validTo.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture),
        };
        if (moduleCodes.Count > 0)
        {
            entries["modules"] = string.Join(",", moduleCodes);
        }

        var printForSign = BuildPrintForSign(entries);
        var hash = SHA256.HashData(Encoding.UTF8.GetBytes(printForSign));
        var signature = Convert.ToBase64String(_rsa.SignHash(hash, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1));

        var sb = new StringBuilder();
        sb.Append('[').Append(ProductSection).Append("]\r\n");
        foreach (var kv in entries)
        {
            sb.Append(kv.Key).Append('=').Append(kv.Value).Append("\r\n");
        }
        sb.Append("sig=").Append(signature).Append("\r\n");
        return sb.ToString();
    }
}
