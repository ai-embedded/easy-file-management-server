#ifndef SERVER_CONFIG_H
#define SERVER_CONFIG_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 网络配置默认值 ==================== */
#define DEFAULT_HOST "0.0.0.0"
#define DEFAULT_PORT 8765
#define DEFAULT_ROOT_DIR "../tcp_test_root"

/* ==================== TCP 配置默认值 ==================== */
#define DEFAULT_MAX_CHUNK_BYTES (4 * 1024 * 1024)      /* 4MB */
#define DEFAULT_CHUNK_BYTES (2 * 1024 * 1024)          /* 2MB */
#define DEFAULT_MIN_CHUNK_BYTES (64 * 1024)            /* 64KB */
#define DEFAULT_SESSION_TIMEOUT_SECONDS 600            /* 10分钟 */

/* ==================== FTP 配置默认值 ==================== */
#define DEFAULT_FTP_PASSIVE_MODE 1                     /* 启用被动模式 */
#define DEFAULT_FTP_BUFFER_SIZE (256 * 1024)           /* 256KB */
#define DEFAULT_FTP_CONTROL_PORT 2121
#define DEFAULT_FTP_DATA_PORT_MIN 30000
#define DEFAULT_FTP_DATA_PORT_MAX 30100
#define DEFAULT_FTP_ENABLE_TLS 0                       /* 禁用 TLS */

/* ==================== 缓冲区大小配置 ==================== */
#define CONFIG_HOST_BUFFER_SIZE 64
#define CONFIG_ROOT_DIR_BUFFER_SIZE 512

typedef struct FtpRuntimeConfig
{
	int passive_mode;
	size_t buffer_size;
	int control_port;
	int data_port_min;
	int data_port_max;
	int enable_tls;
} FtpRuntimeConfig;

typedef struct ServerConfig
{
	char host[CONFIG_HOST_BUFFER_SIZE];
	int port;
	char root_dir[CONFIG_ROOT_DIR_BUFFER_SIZE];
	size_t max_chunk_bytes;
	size_t default_chunk_bytes;
	size_t min_chunk_bytes;
	int session_timeout_seconds;
	FtpRuntimeConfig ftp;
} ServerConfig;

/* 初始化配置(使用宏定义的默认值) */
void server_config_init(ServerConfig *config);

/* 打印配置信息到日志 */
void server_config_print(const ServerConfig *config);

#ifdef __cplusplus
}
#endif

#endif /* SERVER_CONFIG_H */
