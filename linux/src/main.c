#include "logger.h"
#include "server_config.h"
#include "tcp_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <strings.h>
#else
#define strcasecmp _stricmp
#endif

static void print_usage(const char *program)
{
	printf("用法: %s [选项]\n", program);
	printf("选项:\n");
	printf("  --host <地址>        覆盖监听地址 (默认: %s)\n", DEFAULT_HOST);
	printf("  --port <端口>        覆盖监听端口 (默认: %d)\n", DEFAULT_PORT);
	printf("  --root <目录>        覆盖根目录 (默认: %s)\n", DEFAULT_ROOT_DIR);
	printf("  --log <文件>         指定日志文件 (默认: server.log)\n");
	printf("  --log-level <级别>   日志级别: debug/info/warn/error (默认: info)\n");
	printf("  --help               显示帮助\n");
}

static LogLevel parse_log_level(const char *value)
{
	if (!value)
		return LOG_LEVEL_INFO;
	if (strcasecmp(value, "debug") == 0)
		return LOG_LEVEL_DEBUG;
	if (strcasecmp(value, "info") == 0)
		return LOG_LEVEL_INFO;
	if (strcasecmp(value, "warn") == 0)
		return LOG_LEVEL_WARN;
	if (strcasecmp(value, "error") == 0)
		return LOG_LEVEL_ERROR;
	return LOG_LEVEL_INFO;
}

int main(int argc, char **argv)
{
	const char *log_path = "server.log";
	const char *override_host = NULL;
	const char *override_root = NULL;
	int override_port = -1;
	LogLevel log_level = LOG_LEVEL_INFO;

	for (int i = 1; i < argc; ++i)
	{
		if (strcmp(argv[i], "--help") == 0)
		{
			print_usage(argv[0]);
			return 0;
		}
		else if (strcmp(argv[i], "--host") == 0 && i + 1 < argc)
		{
			override_host = argv[++i];
		}
		else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)
		{
			override_port = atoi(argv[++i]);
		}
		else if (strcmp(argv[i], "--root") == 0 && i + 1 < argc)
		{
			override_root = argv[++i];
		}
		else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc)
		{
			log_path = argv[++i];
		}
		else if (strcmp(argv[i], "--log-level") == 0 && i + 1 < argc)
		{
			log_level = parse_log_level(argv[++i]);
		}
	}

	if (logger_init(log_path, log_level) != 0)
	{
		fprintf(stderr, "无法初始化日志文件: %s\n", log_path);
		return 1;
	}

	ServerConfig config;
	server_config_init(&config);

	/* 应用命令行覆盖参数 */
	if (override_host)
	{
		strncpy(config.host, override_host, sizeof(config.host) - 1);
		config.host[sizeof(config.host) - 1] = '\0';
	}
	if (override_port > 0)
		config.port = override_port;
	if (override_root)
	{
		strncpy(config.root_dir, override_root, sizeof(config.root_dir) - 1);
		config.root_dir[sizeof(config.root_dir) - 1] = '\0';
	}

	srand((unsigned int)time(NULL));

	int result = tcp_server_run(&config);
	logger_shutdown();
	return result == 0 ? 0 : 1;
}
