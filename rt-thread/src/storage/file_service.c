#include <rtthread.h>
#define DBG_TAG "tcp.file"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <dfs_posix.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include "common/server_config.h"
#include "storage/file_service.h"

/**
 * @brief 将相对路径归一化并剔除 ".." 等危险段，保证访问安全。
 */
static rt_err_t sanitize_path(const char *input, char *output, rt_size_t size)
{
	if (!input || !output || size == 0)
	{
		return -RT_ERROR;
	}
	char temp[256];
	memset(temp, 0, sizeof(temp));
	const char *cursor = input;
	if (*cursor == '/')
	{
		cursor++;
	}
	int first = 1;
	while (*cursor)
	{
		char segment[64];
		int seg_len = 0;
		while (*cursor && *cursor != '/' && seg_len < (int)(sizeof(segment) - 1))
		{
			segment[seg_len++] = *cursor++;
		}
		segment[seg_len] = '\0';
		if (*cursor == '/')
		{
			cursor++;
		}
		if (seg_len == 0 || strcmp(segment, ".") == 0)
		{
			continue;
		}
		if (strcmp(segment, "..") == 0)
		{
			return -RT_ERROR;
		}
		if (!first)
		{
			strncat(temp, "/", sizeof(temp) - strlen(temp) - 1);
		}
		strncat(temp, segment, sizeof(temp) - strlen(temp) - 1);
		first = 0;
	}
	if (strlen(temp) == 0)
	{
		strncpy(output, "", size);
	}
	else
	{
		strncpy(output, temp, size - 1);
		output[size - 1] = '\0';
	}
	return RT_EOK;
}

/**
 * @brief 基于根目录拼接安全的绝对路径。
 */
static rt_err_t build_absolute_path(const server_context_t *context, const char *path,
				const char *name, char *output, rt_size_t size)
{
	char normalized[256] = {0};
	if (path && path[0] && strcmp(path, "/") != 0)
	{
		if (sanitize_path(path, normalized, sizeof(normalized)) != RT_EOK)
		{
			return -RT_ERROR;
		}
	}
	else
	{
		normalized[0] = '\0';
	}
	char component[128] = {0};
	if (name && name[0])
	{
		if (sanitize_path(name, component, sizeof(component)) != RT_EOK)
		{
			return -RT_ERROR;
		}
	}
	snprintf(output, size, "%s%s%s%s%s", context->root_path,
		normalized[0] ? "/" : "",
		normalized,
		component[0] ? "/" : "",
		component);
	return RT_EOK;
}

rt_err_t file_service_ensure_root(server_context_t *context)
{
	if (!context)
	{
		return -RT_ERROR;
	}
	if (access(context->root_path, 0) != 0)
	{
		if (mkdir(context->root_path, 0) != 0)
		{
			LOG_E("create root %s failed", context->root_path);
			return -RT_ERROR;
		}
	}
	return RT_EOK;
}

/**
 * @brief 将 stat 结果转换为统一响应所需的文件描述。
 */
static void fill_file_info(const server_context_t *context, const char *path,
				const char *entry, const struct stat *st, file_info_t *info)
{
	memset(info, 0, sizeof(*info));
	strncpy(info->name, entry, sizeof(info->name) - 1);

	char rel_path[256] = {0};
	sanitize_path(path, rel_path, sizeof(rel_path));
	char combined[256] = {0};
	if (rel_path[0])
	{
		snprintf(combined, sizeof(combined), "/%s/%s", rel_path, entry);
	}
	else
	{
		snprintf(combined, sizeof(combined), "/%s", entry);
	}
	strncpy(info->path, combined, sizeof(info->path) - 1);

	if (S_ISDIR(st->st_mode))
	{
		strncpy(info->type, "directory", sizeof(info->type) - 1);
		info->size = 0;
	}
	else
	{
		strncpy(info->type, "file", sizeof(info->type) - 1);
		info->size = st->st_size;
	}
	info->is_readonly = (st->st_mode & S_IWUSR) ? 0 : 1;
	snprintf(info->permissions, sizeof(info->permissions), "%03o", st->st_mode & 0777);
	strncpy(info->mime_type, "application/octet-stream", sizeof(info->mime_type) - 1);

	if (st->st_mtime > 0)
	{
		time_t t = st->st_mtime;
		struct tm tm_result;
		struct tm *tm_ptr = localtime_r(&t, &tm_result);
		if (tm_ptr)
		{
			strftime(info->last_modified, sizeof(info->last_modified), "%Y-%m-%dT%H:%M:%SZ", tm_ptr);
		}
	}
}

rt_err_t file_service_list(const server_context_t *context, const char *path,
				file_info_t **out_list, int *out_count, char *message, rt_size_t message_size)
{
	if (!context || !out_list || !out_count)
	{
		return -RT_ERROR;
	}
	char abs_path[512];
	if (build_absolute_path(context, path, RT_NULL, abs_path, sizeof(abs_path)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	DIR *dir = opendir(abs_path);
	if (!dir)
	{
		if (message)
		{
			snprintf(message, message_size, "目录无法打开");
		}
		return -RT_ERROR;
	}
	file_info_t *list = (file_info_t *)rt_malloc(sizeof(file_info_t) * SERVER_MAX_LIST_FILES);
	if (!list)
	{
		closedir(dir);
		if (message)
		{
			snprintf(message, message_size, "内存不足");
		}
		return -RT_ENOMEM;
	}
	int index = 0;
	struct dirent *entry;
	while ((entry = readdir(dir)) != RT_NULL && index < SERVER_MAX_LIST_FILES)
	{
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
		{
			continue;
		}
		char child_path[512];
		snprintf(child_path, sizeof(child_path), "%s/%s", abs_path, entry->d_name);
		struct stat st;
		if (stat(child_path, &st) != 0)
		{
			continue;
		}
		fill_file_info(context, path, entry->d_name, &st, &list[index]);
		index++;
	}
	closedir(dir);
	*out_list = list;
	*out_count = index;
	if (message)
	{
		snprintf(message, message_size, "共返回%d项", index);
	}
	return RT_EOK;
}

rt_err_t file_service_info(const server_context_t *context, const char *path,
				file_info_t *info, char *message, rt_size_t message_size)
{
	if (!context || !info)
	{
		return -RT_ERROR;
	}
	char abs_path[512];
	if (build_absolute_path(context, path, RT_NULL, abs_path, sizeof(abs_path)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	struct stat st;
	if (stat(abs_path, &st) != 0)
	{
		if (message)
		{
			snprintf(message, message_size, "文件不存在");
		}
		return -RT_ERROR;
	}
	const char *name = strrchr(abs_path, '/');
	name = name ? name + 1 : abs_path;
	fill_file_info(context, path ? path : "/", name, &st, info);
	if (message)
	{
		snprintf(message, message_size, "信息获取成功");
	}
	return RT_EOK;
}

rt_err_t file_service_delete(const server_context_t *context, const char *path,
				char *message, rt_size_t message_size)
{
	char abs_path[512];
	if (build_absolute_path(context, path, RT_NULL, abs_path, sizeof(abs_path)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	struct stat st;
	if (stat(abs_path, &st) != 0)
	{
		if (message)
		{
			snprintf(message, message_size, "目标不存在");
		}
		return -RT_ERROR;
	}
	int ret = 0;
	if (S_ISDIR(st.st_mode))
	{
		ret = rmdir(abs_path);
	}
	else
	{
		ret = unlink(abs_path);
	}
	if (ret != 0)
	{
		if (message)
		{
			snprintf(message, message_size, "删除失败");
		}
		return -RT_ERROR;
	}
	if (message)
	{
		snprintf(message, message_size, "删除成功");
	}
	return RT_EOK;
}

rt_err_t file_service_rename(const server_context_t *context, const char *old_path,
				const char *new_path, char *message, rt_size_t message_size)
{
	char src[512];
	char dst[512];
	if (build_absolute_path(context, old_path, RT_NULL, src, sizeof(src)) != RT_EOK ||
		build_absolute_path(context, new_path, RT_NULL, dst, sizeof(dst)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	if (rename(src, dst) != 0)
	{
		if (message)
		{
			snprintf(message, message_size, "重命名失败");
		}
		return -RT_ERROR;
	}
	if (message)
	{
		snprintf(message, message_size, "重命名成功");
	}
	return RT_EOK;
}

rt_err_t file_service_create_dir(const server_context_t *context, const char *parent,
				const char *name, char *message, rt_size_t message_size)
{
	char abs_path[512];
	if (build_absolute_path(context, parent, name, abs_path, sizeof(abs_path)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	if (mkdir(abs_path, 0) != 0)
	{
		if (message)
		{
			snprintf(message, message_size, "目录创建失败");
		}
		return -RT_ERROR;
	}
	if (message)
	{
		snprintf(message, message_size, "目录创建成功");
	}
	return RT_EOK;
}

rt_err_t file_service_read_chunk(const server_context_t *context, const char *path,
				int32_t chunk_size, int32_t chunk_index, uint8_t **out_data,
				rt_size_t *out_length, int64_t *out_file_size, int32_t *out_total_chunks,
				char *message, rt_size_t message_size)
{
	if (!context || !out_data || !out_length)
	{
		return -RT_ERROR;
	}
	char abs_path[512];
	if (build_absolute_path(context, path, RT_NULL, abs_path, sizeof(abs_path)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	int fd = open(abs_path, O_RDONLY, 0);
	if (fd < 0)
	{
		if (message)
		{
			snprintf(message, message_size, "文件无法打开");
		}
		return -RT_ERROR;
	}
	struct stat st;
	if (fstat(fd, &st) != 0)
	{
		close(fd);
		return -RT_ERROR;
	}
	if (out_file_size)
	{
		*out_file_size = st.st_size;
	}
	int32_t chunk_bytes = chunk_size;
	if (chunk_bytes <= 0)
	{
		chunk_bytes = context->chunk_default;
	}
	if (chunk_bytes < context->chunk_min)
	{
		chunk_bytes = context->chunk_min;
	}
	if (chunk_bytes > context->chunk_max)
	{
		chunk_bytes = context->chunk_max;
	}
	if (out_total_chunks)
	{
		int64_t total = (st.st_size + chunk_bytes - 1) / chunk_bytes;
		*out_total_chunks = (int32_t)total;
	}
	int64_t offset = (int64_t)chunk_index * chunk_bytes;
	if (offset >= st.st_size)
	{
		offset = st.st_size;
	}
	lseek(fd, offset, SEEK_SET);
	uint8_t *buffer = (uint8_t *)rt_malloc(chunk_bytes);
	if (!buffer)
	{
		close(fd);
		return -RT_ENOMEM;
	}
	int read_bytes = read(fd, buffer, chunk_bytes);
	close(fd);
	if (read_bytes < 0)
	{
		rt_free(buffer);
		return -RT_ERROR;
	}
	*out_data = buffer;
	*out_length = read_bytes;
	if (message)
	{
		snprintf(message, message_size, "读取成功");
	}
	return RT_EOK;
}

rt_err_t file_service_prepare_upload(server_context_t *context, transfer_session_t *session,
				char *message, rt_size_t message_size)
{
	if (!context || !session)
	{
		return -RT_ERROR;
	}
	char abs_path[512];
	if (build_absolute_path(context, session->path, session->filename, abs_path, sizeof(abs_path)) != RT_EOK)
	{
		if (message)
		{
			snprintf(message, message_size, "非法路径");
		}
		return -RT_ERROR;
	}
	int fd = open(abs_path, O_RDWR | O_CREAT | O_TRUNC, 0);
	if (fd < 0)
	{
		if (message)
		{
			snprintf(message, message_size, "文件创建失败");
		}
		return -RT_ERROR;
	}
	if (session->file_size > 0)
	{
		if (lseek(fd, session->file_size - 1, SEEK_SET) >= 0)
		{
			uint8_t zero = 0;
			write(fd, &zero, 1);
		}
		lseek(fd, 0, SEEK_SET);
	}
	session->direct_fd = fd;
	if (message)
	{
		snprintf(message, message_size, "上传会话已创建");
	}
	return RT_EOK;
}

rt_err_t file_service_write_chunk(transfer_session_t *session, int32_t chunk_index,
				const uint8_t *data, rt_size_t length, char *message, rt_size_t message_size)
{
	if (!session || !data)
	{
		return -RT_ERROR;
	}
	if (session->direct_fd < 0)
	{
		if (message)
		{
			snprintf(message, message_size, "会话未初始化");
		}
		return -RT_ERROR;
	}
	int32_t chunk_bytes = session->chunk_size > 0 ? session->chunk_size : SERVER_DEFAULT_CHUNK_SIZE;
	int64_t offset = (int64_t)chunk_index * chunk_bytes;
	if (lseek(session->direct_fd, offset, SEEK_SET) < 0)
	{
		return -RT_ERROR;
	}
	ssize_t written = write(session->direct_fd, data, length);
	if (written < 0 || (rt_size_t)written != length)
	{
		return -RT_ERROR;
	}
	session->bytes_done += length;
	session->next_chunk = chunk_index + 1;
	if (message)
	{
		snprintf(message, message_size, "已接收第%d块", chunk_index);
	}
	return RT_EOK;
}
