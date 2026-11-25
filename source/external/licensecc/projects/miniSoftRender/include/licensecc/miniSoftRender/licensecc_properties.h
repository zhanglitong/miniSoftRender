/**
 * licensecc 项目属性头（由 lccgen project initialize 生成的文件的手工等价版本）。
 *
 * 本项目的 licensecc 以三方库形式编译（不使用 lccgen），因此该文件与
 * public_key.h 一起手工维护：私钥仅保存在服务端 server/config/license_private_key.pem。
 */

#ifndef BUILD_PROPERTIES_H_
#define BUILD_PROPERTIES_H_

// clang-format off
#define LCC_PROJECT_NAME "miniSoftRender"
#define LCC_PROJECT_INT_VERSION \
	(1 * 10000 + 0 * 100 + 0)
#define LCC_PROJECT_VERSION "1.0.0"
// clang-format on

// License retrieval configuration
#ifndef FIND_LICENSE_NEAR_MODULE
#define FIND_LICENSE_NEAR_MODULE true
#endif
#define FIND_LICENSE_WITH_ENV_VAR false

/**
 * License file name extension
 */
#define LCC_LICENSE_FILE_EXTENSION ".lic"
#define LCC_LICENSE_LOCATION_ENV_VAR "LICENSE_LOCATION"
#define LCC_LICENSE_DATA_ENV_VAR "LICENSE_DATA"

// Api structure limits
/**
 * Maximum size of a license file or base64 data
 * Prevent people from replacing the license with a large file and make the software crash.
 */
#define LCC_API_MAX_LICENSE_DATA_LENGTH 1024 * 8

// define api structure sizes

/*
 * size of the buffer to allocate for the pc identifier
 */
#define LCC_API_PC_IDENTIFIER_SIZE ((HW_IDENTIFIER_PROPRIETARY_DATA + 1) * 5 / 3)
#define LCC_API_PROPRIETARY_DATA_SIZE 64
#define LCC_API_AUDIT_EVENT_NUM 5
#define LCC_API_AUDIT_EVENT_PARAM2 255
#define LCC_API_VERSION_LENGTH 15
#define LCC_API_FEATURE_NAME_SIZE 15
#define LCC_API_EXPIRY_DATE_SIZE 10
#define LCC_API_ERROR_BUFFER_SIZE 256

/**
This definition allows to specify a custom expression to verify the magic number passed in by the api.
*/
// clang-format off
#define LCC_VERIFY_MAGIC (lic_info.m_magic == 0)
// clang-format on

/**
 *
 * Environment variable name that if defined will change the identification strategy used to generate the hardware
 * identifier. If a client has an unstable pc-identifier use this variable to generate one. Valid values are integers
 * defined in `LCC_IDENTIFICATION_STRATEGY` enum.
 */
#define LCC_IDENTIFICATION_STRATEGY_ENV_VAR "IDENTIFICATION_STRATEGY"

/**
 * \enum LCC_API_HW_IDENTIFICATION_STRATEGY
 *
 * This enum list all the possible pc identification strategy. It is to be used as a parameter of ::identify_pc
 *
 * ::STRATEGY_DEFAULT Should be used in most cases.
 */
enum LCC_API_HW_IDENTIFICATION_STRATEGY {
	STRATEGY_NONE = -2,
	/**
	 * \brief Default strategy.
	 *
	 * This strategy first checks the content of the environment variable `IDENTIFICATION_STRATEGY`. If the variable
	 * is defined it will use the strategy specified in there, if not defined it will try to detect which virtual
	 * environment the software is running in.
	 *  - If no virtual environment is detected it will try the strategies defined in ::LCC_BARE_TO_METAL_STRATEGIES
	 *  - If it detects the software is running in a virtual machine it will use ::LCC_VM_STRATEGIES
	 *  - If it detects the software is running in a docker or in an LXC it will use ::LCC_DOCKER_STRATEGIES or
	 * ::LCC_DOCKER_STRATEGIES
	 *  - If it detects the software is running in a virtual machine in the cloud it will use ::LCC_CLOUD_STRATEGIES
	 */
	STRATEGY_DEFAULT = -1,
	/**
	 * \brief Uses mac address to generate hardware id.
	 *
	 * This strategy use the mac address of one of the network adapters to generate the hardware identifier.
	 * Network adapters are scored using their names, trying to avoid vpn adapters and virtual devices.
	 * Mac address should be unique in the subnetwork, so this strategy poses some limitation on the number of licenses
	 * that can be in use in the same subnet.
	 */
	STRATEGY_ETHERNET = 0,
	STRATEGY_IP_ADDRESS = 1,
	STRATEGY_DISK = 2,
	STRATEGY_CPU_MODEL = 3,
	/**
	 * Uses OS-specific identifier to generate hardware id.
	 *
	 * This strategy uses the OS-specific machine identifier (e.g., /etc/machine-id on Linux,
	 * ProductId on Windows) to generate the hardware identifier.
	 */
	STRATEGY_SYSTEM_ID = 4

};

/**
 * @addtogroup strategies
 * @{
 *
 * The following group of settings change the behavior of the underlying strategy selection
 * when LCC_API_HW_IDENTIFICATION_STRATEGY::STRATEGY_DEFAULT is choosen.
 */
/**
 *
 * List the strategies used when no virtual envrionment is detected
 */
#define LCC_BARE_TO_METAL_STRATEGIES {STRATEGY_DISK, STRATEGY_SYSTEM_ID, STRATEGY_CPU_MODEL, STRATEGY_NONE}
/**
 * List the strategies used when the software is executing in a virtual machine
 */
#define LCC_VM_STRATEGIES {STRATEGY_ETHERNET, STRATEGY_SYSTEM_ID, STRATEGY_NONE}
/**
 * List the strategies used when it's detected a VM executed execution in the cloud.
 * CPU_MODEL is not very restrictive. Need to debug with Inspector.
 */
#define LCC_CLOUD_STRATEGIES {STRATEGY_CPU_MODEL, STRATEGY_NONE}

#define LCC_LXC_STRATEGIES {STRATEGY_ETHERNET, STRATEGY_SYSTEM_ID, STRATEGY_CPU_MODEL, STRATEGY_NONE}
#define LCC_DOCKER_STRATEGIES {STRATEGY_CPU_MODEL, STRATEGY_NONE}

/**
 * @}
 */

/**
 * Lenght of the proprietary data contained in the pc identifier.
 * The full lenght of the data is HW_IDENTIFIER_PROPRIETARY_DATA + 1
 *
 * To get the lenght of the pc identifier consider that the data will be encoded
 * in base64 and separated by "-" every 4 digits so the pc
 * identifier will be (HW_IDENTIFIER_PROPRIETARY_DATA + 1)*5/3 - 1
 * (-1 because there is no "-" in the end) bytes long.
 */
#define HW_IDENTIFIER_PROPRIETARY_DATA 8

/**
 * If == 0 do not add default limits to the verifier.
 *
 */
#ifndef LCC_ADD_DEFAULT_LIMITS
#define LCC_ADD_DEFAULT_LIMITS 1
#endif
/**
 * Host name of the NTP server used to verify the license dates.
 */
#ifndef LCC_NTP_SERVER_NAME
#define LCC_NTP_SERVER_NAME "pool.ntp.org"
#endif
/**
 * LCC_NTP_CHECK_NO:       never query the NTP server, dates verified against the system clock only.
 * LCC_NTP_CHECK_OPTIONAL: if the server answers use its time, otherwise fall back to the system clock.
 * LCC_NTP_CHECK_REQUIRED: the server must answer, otherwise the license is rejected.
 */
#define LCC_NTP_CHECK_NO 0
#define LCC_NTP_CHECK_OPTIONAL 1
#define LCC_NTP_CHECK_REQUIRED 2
#ifndef LCC_NTP_CHECK
#define LCC_NTP_CHECK LCC_NTP_CHECK_OPTIONAL
#endif
/**
 * Maximum allowed difference, in seconds, between the system clock and the NTP server time.
 */
#ifndef LCC_MAX_ALLOWED_OFFSET_SEC
#define LCC_MAX_ALLOWED_OFFSET_SEC 3600
#endif

#endif
