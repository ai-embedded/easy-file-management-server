#include "server_config.h"
#include "logger.h"

#include <string.h>

#define CONFIG_TAG "CONFIG"

void server_config_init(ServerConfig *config)
{
	if (!config)
		return;

	memset(config, 0, sizeof(*config));

	/* 网络配置 */
	strncpy(config->host, DEFAULT_HOST, sizeof(config->host) - 1);
	config->port = DEFAULT_PORT;
	strncpy(config->root_dir, DEFAULT_ROOT_DIR, sizeof(config->root_dir) - 1);

	/* TCP 配置 */
	config->max_chunk_bytes = DEFAULT_MAX_CHUNK_BYTES;
	config->default_chunk_bytes = DEFAULT_CHUNK_BYTES;
	config->min_chunk_bytes = DEFAULT_MIN_CHUNK_BYTES;
	config->session_timeout_seconds = DEFAULT_SESSION_TIMEOUT_SECONDS;

	/* FTP 配置 */
	config->ftp.passive_mode = DEFAULT_FTP_PASSIVE_MODE;
	config->ftp.buffer_size = DEFAULT_FTP_BUFFER_SIZE;
	config->ftp.control_port = DEFAULT_FTP_CONTROL_PORT;
	config->ftp.data_port_min = DEFAULT_FTP_DATA_PORT_MIN;
	config->ftp.data_port_max = DEFAULT_FTP_DATA_PORT_MAX;
	config->ftp.enable_tls = DEFAULT_FTP_ENABLE_TLS;
}

void server_config_print(const ServerConfig *config)
{
	if (!config)
		return;

	LOG_INFO(CONFIG_TAG, "监听地址: %s:%d", config->host, config->port);
	LOG_INFO(CONFIG_TAG, "根目录: %s", config->root_dir);
	LOG_INFO(CONFIG_TAG, "Chunk 限制: min=%zu default=%zu max=%zu",
		config->min_chunk_bytes, config->default_chunk_bytes, config->max_chunk_bytes);
	LOG_INFO(CONFIG_TAG, "会话超时: %d 秒", config->session_timeout_seconds);
	LOG_INFO(CONFIG_TAG, "FTP 参数: passive=%s buffer=%zu control=%d dataRange=[%d,%d] tls=%s",
		config->ftp.passive_mode ? "true" : "false",
		config->ftp.buffer_size,
		config->ftp.control_port,
		config->ftp.data_port_min,
		config->ftp.data_port_max,
		config->ftp.enable_tls ? "true" : "false");
}
