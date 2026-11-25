/**
 * licensecc 校验冒烟测试。
 *
 * 用法：
 *   test.license --id                  仅打印本机硬件标识（注册时需要上报）
 *   test.license <license.lic>         校验指定 license 文件
 */

#include <cstdio>
#include <cstring>

#include <licensecc/licensecc.h>

static const char* event_name(LCC_EVENT_TYPE ev) {
    switch (ev) {
        case LICENSE_FILE_NOT_FOUND: return "LICENSE_FILE_NOT_FOUND";
        case LICENSE_SERVER_NOT_FOUND: return "LICENSE_SERVER_NOT_FOUND";
        case ENVIRONMENT_VARIABLE_NOT_DEFINED: return "ENVIRONMENT_VARIABLE_NOT_DEFINED";
        case FILE_FORMAT_NOT_RECOGNIZED: return "FILE_FORMAT_NOT_RECOGNIZED";
        case LICENSE_MALFORMED: return "LICENSE_MALFORMED";
        case PRODUCT_NOT_LICENSED: return "PRODUCT_NOT_LICENSED";
        case PRODUCT_EXPIRED: return "PRODUCT_EXPIRED";
        case LICENSE_CORRUPTED: return "LICENSE_CORRUPTED";
        case IDENTIFIERS_MISMATCH: return "IDENTIFIERS_MISMATCH";
        case IDENTIFIER_NOT_AVAILABLE: return "IDENTIFIER_NOT_AVAILABLE";
        case TIME_OUT_OF_SYNC: return "TIME_OUT_OF_SYNC";
        case LCC_INTERNAL_ERROR: return "LCC_INTERNAL_ERROR";
        case LICENSE_OK: return "LICENSE_OK";
        case LICENSE_SPECIFIED: return "LICENSE_SPECIFIED";
        case LICENSE_FOUND: return "LICENSE_FOUND";
        case PRODUCT_FOUND: return "PRODUCT_FOUND";
        case SIGNATURE_VERIFIED: return "SIGNATURE_VERIFIED";
        default: return "UNKNOWN";
    }
}

int main(int argc, char** argv) {
    char pc_identifier[LCC_API_PC_IDENTIFIER_SIZE] = {0};
    ExecutionEnvironmentInfo env = {};
    const bool id_ok = identify_pc(STRATEGY_DEFAULT, pc_identifier, &env);
    std::printf("identify_pc=%d id=[%s] virtualization=%d detail=%d cloud=%d\n", id_ok ? 1 : 0, pc_identifier,
                static_cast<int>(env.virtualization), static_cast<int>(env.virtualization_detail),
                static_cast<int>(env.cloud_provider));

    if (argc < 2 || std::strcmp(argv[1], "--id") == 0) {
        return id_ok ? 0 : 1;
    }

    LicenseLocation loc = {};
    loc.license_data_type = LICENSE_PATH;
    std::strncpy(loc.licenseData, argv[1], sizeof(loc.licenseData) - 1);

    CallerInformations caller = {};
    caller.magic = 0;

    LicenseInfo info = {};
    const LCC_EVENT_TYPE ev = acquire_license(&caller, &loc, &info);

    std::printf("acquire_license=%d (%s)\n", static_cast<int>(ev), event_name(ev));
    std::printf("  expiry_date=[%s] has_expiry=%d days_left=%u linked_to_pc=%d extra=[%s] lic_ver=%d\n",
                info.expiry_date, info.has_expiry ? 1 : 0, info.days_left, info.linked_to_pc ? 1 : 0,
                info.proprietary_data, info.license_version);
    for (int i = 0; i < LCC_API_AUDIT_EVENT_NUM; ++i) {
        if (info.status[i].event_type == 0) {
            continue;
        }
        std::printf("  event[%d] %s ref=[%s]\n", i, event_name(info.status[i].event_type),
                    info.status[i].license_reference);
    }
    return ev == LICENSE_OK ? 0 : 2;
}
