#include "logger.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *s_log_file = NULL;
static LogLevel s_log_level = LOG_LEVEL_INFO;

static const char *level_to_string(LogLevel level)
{
	switch (level)
	{
	case LOG_LEVEL_DEBUG:
		return "DEBUG";
	case LOG_LEVEL_INFO:
		return "INFO";
	case LOG_LEVEL_WARN:
		return "WARN";
	case LOG_LEVEL_ERROR:
	default:
		return "ERROR";
	}
}

int logger_init(const char *file_path, LogLevel level)
{
	s_log_level = level;
	if (file_path && *file_path)
	{
		s_log_file = fopen(file_path, "w");
		if (!s_log_file)
		{
			return -1;
		}
		setvbuf(s_log_file, NULL, _IOLBF, 0);
	}
	return 0;
}

void logger_shutdown(void)
{
	if (s_log_file)
	{
		fclose(s_log_file);
		s_log_file = NULL;
	}
}

void logger_set_level(LogLevel level)
{
	s_log_level = level;
}

LogLevel logger_get_level(void)
{
	return s_log_level;
}

void logger_log(LogLevel level, const char *tag, const char *format, ...)
{
	if (level < s_log_level)
		return;

	char time_buffer[32];
	time_t now = time(NULL);
	struct tm tm_info;
#ifdef _WIN32
	localtime_s(&tm_info, &now);
#else
	localtime_r(&now, &tm_info);
#endif
	strftime(time_buffer, sizeof(time_buffer), "%Y-%m-%d %H:%M:%S", &tm_info);

	va_list args;
	va_start(args, format);
	fprintf(stdout, "%s %-5s [%s] ", time_buffer, level_to_string(level), tag ? tag : "LOG");
	vfprintf(stdout, format, args);
	fprintf(stdout, "\n");
	fflush(stdout);
	va_end(args);

	if (s_log_file)
	{
		va_start(args, format);
		fprintf(s_log_file, "%s %-5s [%s] ", time_buffer, level_to_string(level), tag ? tag : "LOG");
		vfprintf(s_log_file, format, args);
		fprintf(s_log_file, "\n");
		fflush(s_log_file);
		va_end(args);
	}
}
