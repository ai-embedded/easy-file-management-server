#include "file_manager.h"

#include "logger.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#include <sys/stat.h>
#define PATH_SEP '\\'
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#define PATH_SEP '/'
#endif

#define FILE_TAG "FILE"

static char g_root_path[512];

static int sanitize_relative(const char *input, char *output, size_t capacity)
{
	if (!output || capacity == 0)
		return -1;
	output[0] = '\0';
	if (!input || !*input || strcmp(input, "/") == 0)
		return 0;

	char buffer[512];
	strncpy(buffer, input, sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = '\0';

	for (size_t i = 0; buffer[i]; ++i)
	{
		if (buffer[i] == '\\')
			buffer[i] = '/';
	}

	char parts[64][256];
	size_t part_count = 0;
	char *cursor = buffer;
	while (*cursor)
	{
		while (*cursor == '/')
			cursor++;
		if (!*cursor)
			break;
		char *start = cursor;
		while (*cursor && *cursor != '/')
			cursor++;
		size_t length = (size_t)(cursor - start);
		if (length == 0)
			continue;
		if (length == 1 && start[0] == '.')
			continue;
		if (length == 2 && start[0] == '.' && start[1] == '.')
		{
			if (part_count > 0)
				part_count--;
			continue;
		}
		if (length >= sizeof(parts[0]))
			return -1;
		memcpy(parts[part_count], start, length);
		parts[part_count][length] = '\0';
		part_count++;
		if (part_count >= (sizeof(parts) / sizeof(parts[0])))
			return -1;
	}

	output[0] = '\0';
	for (size_t i = 0; i < part_count; ++i)
	{
		if (strlen(output) + strlen(parts[i]) + 2 > capacity)
			return -1;
		if (output[0] != '\0')
			strcat(output, "/");
		strcat(output, parts[i]);
	}

	return 0;
}

static int create_directories(const char *path)
{
	if (!path || !*path)
		return -1;
	char buffer[512];
	strncpy(buffer, path, sizeof(buffer) - 1);
	buffer[sizeof(buffer) - 1] = '\0';
	char *cursor = buffer;
	if (cursor[0] == '\\' || cursor[0] == '/')
		cursor++;
	for (; *cursor; ++cursor)
	{
		if (*cursor == '\\' || *cursor == '/')
		{
			char saved = *cursor;
			*cursor = '\0';
#ifdef _WIN32
			if (_mkdir(buffer) != 0 && errno != EEXIST)
				return -1;
#else
			if (mkdir(buffer, 0775) != 0 && errno != EEXIST)
				return -1;
#endif
			*cursor = saved;
		}
	}
#ifdef _WIN32
	if (_mkdir(buffer) != 0 && errno != EEXIST)
		return -1;
#else
	if (mkdir(buffer, 0775) != 0 && errno != EEXIST)
		return -1;
#endif
	return 0;
}

static int ensure_directory(const char *path)
{
	struct stat st;
	if (stat(path, &st) == 0)
	{
		if (S_ISDIR(st.st_mode))
			return 0;
		return -1;
	}
	return create_directories(path);
}

int file_manager_init(const char *root_dir)
{
	if (!root_dir)
		return -1;

	char absolute[sizeof(g_root_path)];
#ifdef _WIN32
	if (!_fullpath(absolute, root_dir, sizeof(absolute)))
	{
		LOG_ERROR(FILE_TAG, "无法解析根目录路径: %s", root_dir);
		return -1;
	}
#else
	if (!realpath(root_dir, absolute))
	{
		if (errno == ENOENT)
		{
			if (create_directories(root_dir) != 0)
			{
				LOG_ERROR(FILE_TAG, "无法创建根目录: %s", root_dir);
				return -1;
			}
			if (!realpath(root_dir, absolute))
			{
				LOG_ERROR(FILE_TAG, "无法解析根目录: %s", root_dir);
				return -1;
			}
		}
		else
		{
			LOG_ERROR(FILE_TAG, "无法解析根目录: %s", root_dir);
			return -1;
		}
	}
#endif

	if (ensure_directory(absolute) != 0)
	{
		LOG_ERROR(FILE_TAG, "根目录不是有效目录: %s", absolute);
		return -1;
	}
	strncpy(g_root_path, absolute, sizeof(g_root_path) - 1);
	g_root_path[sizeof(g_root_path) - 1] = '\0';
	LOG_INFO(FILE_TAG, "文件根目录初始化: %s", g_root_path);
	return 0;
}

void file_manager_shutdown(void)
{
	g_root_path[0] = '\0';
}

const char *file_manager_root(void)
{
	return g_root_path;
}

int file_manager_normalize(char *path, size_t capacity)
{
	if (!path)
		return -1;
	char sanitized[512];
	if (sanitize_relative(path, sanitized, sizeof(sanitized)) != 0)
		return -1;
	if (strlen(sanitized) + 1 > capacity)
		return -1;
	strncpy(path, sanitized, capacity);
	path[capacity - 1] = '\0';
	return 0;
}

int file_manager_get_absolute(const char *relative, char *buffer, size_t capacity)
{
	if (!buffer || capacity == 0 || g_root_path[0] == '\0')
		return -1;
	char sanitized[512];
	if (sanitize_relative(relative, sanitized, sizeof(sanitized)) != 0)
	{
		LOG_WARN(FILE_TAG, "路径非法: %s", relative ? relative : "<null>");
		return -1;
	}

	if (strlen(g_root_path) + strlen(sanitized) + 2 > capacity)
		return -1;
	strncpy(buffer, g_root_path, capacity - 1);
	buffer[capacity - 1] = '\0';
	if (sanitized[0] != '\0')
	{
		size_t len = strlen(buffer);
		if (len > 0 && buffer[len - 1] != PATH_SEP)
		{
			char sep[2] = { PATH_SEP, '\0' };
			strncat(buffer, sep, capacity - strlen(buffer) - 1);
		}
	#ifdef _WIN32
		char sanitized_platform[sizeof(sanitized)];
		strncpy(sanitized_platform, sanitized, sizeof(sanitized_platform) - 1);
		sanitized_platform[sizeof(sanitized_platform) - 1] = '\0';
		for (size_t i = 0; sanitized_platform[i]; ++i)
		{
			if (sanitized_platform[i] == '/')
				sanitized_platform[i] = PATH_SEP;
		}
		strncat(buffer, sanitized_platform, capacity - strlen(buffer) - 1);
#else
		strncat(buffer, sanitized, capacity - strlen(buffer) - 1);
#endif
	}
	return 0;
}

static void format_permissions(mode_t mode, char *output, size_t capacity)
{
	if (!output || capacity < 4)
		return;
	unsigned int perm = (unsigned int)(mode & 0777U);
	snprintf(output, capacity, "%03o", perm);
}

static void format_timestamp(time_t value, char *buffer, size_t capacity)
{
	if (!buffer)
		return;
	struct tm tm_info;
#ifdef _WIN32
	localtime_s(&tm_info, &value);
#else
	localtime_r(&value, &tm_info);
#endif
	strftime(buffer, capacity, "%Y-%m-%dT%H:%M:%SZ", &tm_info);
}

static void fill_file_info(const char *relative_path, const char *absolute_path, const struct stat *st, FileInfo *info)
{
	memset(info, 0, sizeof(*info));
	const char *name = strrchr(absolute_path, PATH_SEP);
	if (!name)
		name = absolute_path;
	else
		name++;
	strncpy(info->name, name, sizeof(info->name) - 1);
	info->name[sizeof(info->name) - 1] = '\0';
	strncpy(info->path, relative_path, sizeof(info->path) - 1);
	info->path[sizeof(info->path) - 1] = '\0';
	info->type = S_ISDIR(st->st_mode) ? FILE_ENTRY_DIRECTORY : FILE_ENTRY_FILE;
	info->size = (uint64_t)st->st_size;
	format_timestamp(st->st_mtime, info->last_modified, sizeof(info->last_modified));
	format_permissions(st->st_mode, info->permissions, sizeof(info->permissions));
	info->is_readonly = (st->st_mode & S_IWUSR) == 0;
	if (info->type == FILE_ENTRY_FILE)
	{
		strncpy(info->mime_type, "application/octet-stream", sizeof(info->mime_type) - 1);
	}
	else
	{
		strncpy(info->mime_type, "inode/directory", sizeof(info->mime_type) - 1);
	}
}

int file_manager_list(const char *relative_path, FileInfo **infos, size_t *count)
{
	if (!infos || !count)
		return -1;
	*infos = NULL;
	*count = 0;
	char absolute[512];
	if (file_manager_get_absolute(relative_path, absolute, sizeof(absolute)) != 0)
		return -1;

	struct stat st;
	if (stat(absolute, &st) != 0 || !S_ISDIR(st.st_mode))
		return -1;

#ifdef _WIN32
	char search_pattern[600];
	snprintf(search_pattern, sizeof(search_pattern), "%s\\*", absolute);
	WIN32_FIND_DATAA find_data;
	HANDLE hFind = FindFirstFileA(search_pattern, &find_data);
	if (hFind == INVALID_HANDLE_VALUE)
		return -1;

	size_t capacity = 16;
	FileInfo *items = (FileInfo *)calloc(capacity, sizeof(FileInfo));
	if (!items)
	{
		FindClose(hFind);
		return -1;
	}

	do
	{
		const char *name = find_data.cFileName;
		if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
			continue;
		if (*count >= capacity)
		{
			capacity *= 2;
			FileInfo *resized = (FileInfo *)realloc(items, capacity * sizeof(FileInfo));
			if (!resized)
			{
				free(items);
				FindClose(hFind);
				return -1;
			}
			items = resized;
		}
		char child_absolute[600];
		char child_relative[600];
		int abs_written = snprintf(child_absolute, sizeof(child_absolute), "%s\\%s", absolute, name);
		if (abs_written < 0 || (size_t)abs_written >= sizeof(child_absolute))
		{
			LOG_WARN(FILE_TAG, "路径过长，跳过: %s", name);
			continue;
		}
		char sanitized_relative[512];
		int rel_written = snprintf(sanitized_relative, sizeof(sanitized_relative), "%s/%s", relative_path && relative_path[0] ? relative_path : "", name);
		if (rel_written < 0 || (size_t)rel_written >= sizeof(sanitized_relative))
		{
			LOG_WARN(FILE_TAG, "相对路径过长，跳过: %s", name);
			continue;
		}
		if (sanitized_relative[0] != '/')
		{
			char temp[512];
			snprintf(temp, sizeof(temp), "/%s", sanitized_relative);
			strncpy(child_relative, temp, sizeof(child_relative) - 1);
			child_relative[sizeof(child_relative) - 1] = '\0';
		}
		else
		{
			strncpy(child_relative, sanitized_relative, sizeof(child_relative) - 1);
			child_relative[sizeof(child_relative) - 1] = '\0';
		}
		struct stat child_stat;
		stat(child_absolute, &child_stat);
		fill_file_info(child_relative, child_absolute, &child_stat, &items[*count]);
		(*count)++;
	} while (FindNextFileA(hFind, &find_data));

	FindClose(hFind);
	*infos = items;
#else
	DIR *dir = opendir(absolute);
	if (!dir)
		return -1;
	size_t capacity = 16;
	FileInfo *items = (FileInfo *)calloc(capacity, sizeof(FileInfo));
	if (!items)
	{
		closedir(dir);
		return -1;
	}
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL)
	{
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		if (*count >= capacity)
		{
			capacity *= 2;
			FileInfo *resized = (FileInfo *)realloc(items, capacity * sizeof(FileInfo));
			if (!resized)
			{
				free(items);
				closedir(dir);
				return -1;
			}
			items = resized;
		}
		char child_absolute[600];
		int abs_result = snprintf(child_absolute, sizeof(child_absolute), "%s/%s", absolute, entry->d_name);
		if (abs_result < 0 || (size_t)abs_result >= sizeof(child_absolute))
		{
			LOG_WARN(FILE_TAG, "路径过长，跳过: %s", entry->d_name);
			continue;
		}
		char child_relative[600];
		int rel_result;
		if (relative_path && relative_path[0])
			rel_result = snprintf(child_relative, sizeof(child_relative), "%s/%s", relative_path, entry->d_name);
		else
			rel_result = snprintf(child_relative, sizeof(child_relative), "/%s", entry->d_name);
		if (rel_result < 0 || (size_t)rel_result >= sizeof(child_relative))
		{
			LOG_WARN(FILE_TAG, "相对路径过长，跳过: %s", entry->d_name);
			continue;
		}
		struct stat child_stat;
		if (stat(child_absolute, &child_stat) != 0)
			continue;
		fill_file_info(child_relative, child_absolute, &child_stat, &items[*count]);
		(*count)++;
	}
	closedir(dir);
	*infos = items;
#endif
	return 0;
}

void file_manager_free_list(FileInfo *infos)
{
	free(infos);
}

int file_manager_get_info(const char *relative_path, FileInfo *info)
{
	if (!info)
		return -1;
	char absolute[512];
	if (file_manager_get_absolute(relative_path, absolute, sizeof(absolute)) != 0)
		return -1;
	struct stat st;
	if (stat(absolute, &st) != 0)
		return -1;
	fill_file_info(relative_path, absolute, &st, info);
	return 0;
}

int file_manager_read_file(const char *relative_path, uint8_t **data, size_t *size)
{
	if (!data || !size)
		return -1;
	*data = NULL;
	*size = 0;
	char absolute[512];
	if (file_manager_get_absolute(relative_path, absolute, sizeof(absolute)) != 0)
		return -1;
	FILE *fp = fopen(absolute, "rb");
	if (!fp)
		return -1;
	if (fseek(fp, 0, SEEK_END) != 0)
	{
		fclose(fp);
		return -1;
	}
	long length = ftell(fp);
	if (length < 0)
	{
		fclose(fp);
		return -1;
	}
	rewind(fp);
	uint8_t *buffer = (uint8_t *)malloc((size_t)length);
	if (!buffer)
	{
		fclose(fp);
		return -1;
	}
	if (length > 0 && fread(buffer, 1, (size_t)length, fp) != (size_t)length)
	{
		free(buffer);
		fclose(fp);
		return -1;
	}
	fclose(fp);
	*data = buffer;
	*size = (size_t)length;
	return 0;
}

int file_manager_write_file(const char *relative_path, const uint8_t *data, size_t size)
{
	char absolute[512];
	if (file_manager_get_absolute(relative_path, absolute, sizeof(absolute)) != 0)
		return -1;
	char directory[512];
	strncpy(directory, absolute, sizeof(directory) - 1);
	directory[sizeof(directory) - 1] = '\0';
	char *last_sep = strrchr(directory, PATH_SEP);
	if (last_sep)
	{
		*last_sep = '\0';
		ensure_directory(directory);
	}
	FILE *fp = fopen(absolute, "wb");
	if (!fp)
		return -1;
	if (size > 0 && fwrite(data, 1, size, fp) != size)
	{
		fclose(fp);
		return -1;
	}
	fclose(fp);
	return 0;
}

static int remove_directory_recursive(const char *path)
{
#ifdef _WIN32
	WIN32_FIND_DATAA find_data;
	char search_path[600];
	snprintf(search_path, sizeof(search_path), "%s\\*", path);
	HANDLE hFind = FindFirstFileA(search_path, &find_data);
	if (hFind == INVALID_HANDLE_VALUE)
		return RemoveDirectoryA(path) ? 0 : -1;
	do
	{
		if (strcmp(find_data.cFileName, ".") == 0 || strcmp(find_data.cFileName, "..") == 0)
			continue;
		char child_path[600];
		snprintf(child_path, sizeof(child_path), "%s\\%s", path, find_data.cFileName);
		if (find_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			remove_directory_recursive(child_path);
		}
		else
		{
			DeleteFileA(child_path);
		}
	} while (FindNextFileA(hFind, &find_data));
	FindClose(hFind);
	return RemoveDirectoryA(path) ? 0 : -1;
#else
	DIR *dir = opendir(path);
	if (!dir)
		return rmdir(path);
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL)
	{
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		char child_path[600];
		snprintf(child_path, sizeof(child_path), "%s/%s", path, entry->d_name);
		struct stat st;
		if (stat(child_path, &st) == 0 && S_ISDIR(st.st_mode))
		{
			remove_directory_recursive(child_path);
		}
		else
		{
			remove(child_path);
		}
	}
	closedir(dir);
	return rmdir(path);
#endif
}

int file_manager_delete(const char *relative_path)
{
	char absolute[512];
	if (file_manager_get_absolute(relative_path, absolute, sizeof(absolute)) != 0)
		return -1;
	struct stat st;
	if (stat(absolute, &st) != 0)
		return -1;
	if (S_ISDIR(st.st_mode))
		return remove_directory_recursive(absolute);
	return remove(absolute);
}

int file_manager_rename(const char *old_path, const char *new_path, int allow_overwrite)
{
	char old_abs[512];
	char new_abs[512];
	if (file_manager_get_absolute(old_path, old_abs, sizeof(old_abs)) != 0)
		return -1;
	if (file_manager_get_absolute(new_path, new_abs, sizeof(new_abs)) != 0)
		return -1;
	if (!allow_overwrite)
	{
		struct stat st;
		if (stat(new_abs, &st) == 0)
			return -1;
	}
	char directory[512];
	strncpy(directory, new_abs, sizeof(directory) - 1);
	directory[sizeof(directory) - 1] = '\0';
	char *last_sep = strrchr(directory, PATH_SEP);
	if (last_sep)
	{
		*last_sep = '\0';
		ensure_directory(directory);
	}
	return rename(old_abs, new_abs);
}

int file_manager_create_directory(const char *parent, const char *name)
{
	char combined[512];
	if (parent && parent[0] && strcmp(parent, "/") != 0)
		snprintf(combined, sizeof(combined), "%s/%s", parent, name);
	else
		snprintf(combined, sizeof(combined), "/%s", name);
	char absolute[512];
	if (file_manager_get_absolute(combined, absolute, sizeof(absolute)) != 0)
		return -1;
	return ensure_directory(absolute);
}

int file_manager_ensure_parent_dir(const char *relative_path)
{
	char absolute[512];
	if (file_manager_get_absolute(relative_path, absolute, sizeof(absolute)) != 0)
		return -1;
	char directory[512];
	strncpy(directory, absolute, sizeof(directory) - 1);
	directory[sizeof(directory) - 1] = '\0';
	char *last_sep = strrchr(directory, PATH_SEP);
	if (!last_sep)
		return 0;
	*last_sep = '\0';
	return ensure_directory(directory);
}
