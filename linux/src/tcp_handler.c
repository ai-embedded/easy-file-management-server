#include "tcp_handler.h"

#include "file_manager.h"
#include "logger.h"
#include "platform.h"
#include "protocol_common.h"
#include "session_manager.h"

#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#endif

#define SERVER_TAG "TCP_SERVER"
#define FORMAT_PROTOBUF 0x02

typedef struct TcpServer
{
	ServerConfig config;
	socket_handle listen_socket;
	int running;
} TcpServer;

typedef struct ClientContext
{
	TcpServer *server;
	socket_handle socket;
	char address[64];
	uint16_t sequence;
} ClientContext;

static volatile sig_atomic_t g_should_stop = 0;

static void handle_signal(int signal_value)
{
	(void)signal_value;
	g_should_stop = 1;
}

static uint64_t now_millis(void)
{
#ifdef _WIN32
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	ULONGLONG tmp = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
	return tmp / 10000ULL;
#else
	struct timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
#endif
}

static int read_exact(socket_handle sock, uint8_t *buffer, size_t length)
{
	size_t total = 0;
	while (total < length)
	{
#ifdef _WIN32
		int received = recv(sock, (char *)(buffer + total), (int)(length - total), 0);
#else
		ssize_t received = recv(sock, buffer + total, length - total, 0);
#endif
		if (received <= 0)
			return -1;
		total += (size_t)received;
	}
	return 0;
}

static int send_all(socket_handle sock, const uint8_t *buffer, size_t length)
{
	size_t total = 0;
	while (total < length)
	{
#ifdef _WIN32
		int sent = send(sock, (const char *)(buffer + total), (int)(length - total), 0);
#else
		ssize_t sent = send(sock, buffer + total, length - total, 0);
#endif
		if (sent <= 0)
			return -1;
		total += (size_t)sent;
	}
	return 0;
}

static const char *command_to_string(uint8_t command)
{
	switch (command)
	{
	case CMD_PING:
		return "PING";
	case CMD_PONG:
		return "PONG";
	case CMD_CONNECT:
		return "CONNECT";
	case CMD_DISCONNECT:
		return "DISCONNECT";
	case CMD_LIST_FILES:
		return "LIST_FILES";
	case CMD_FILE_INFO:
		return "FILE_INFO";
	case CMD_CREATE_DIR:
		return "CREATE_DIR";
	case CMD_DELETE_FILE:
		return "DELETE_FILE";
	case CMD_RENAME_FILE:
		return "RENAME_FILE";
	case CMD_UPLOAD_FILE:
		return "UPLOAD_FILE";
	case CMD_DOWNLOAD_FILE:
		return "DOWNLOAD_FILE";
	case CMD_UPLOAD_REQ:
		return "UPLOAD_REQ";
	case CMD_UPLOAD_DATA:
		return "UPLOAD_DATA";
	case CMD_UPLOAD_END:
		return "UPLOAD_END";
	case CMD_DOWNLOAD_REQ:
		return "DOWNLOAD_REQ";
	case CMD_DOWNLOAD_DATA:
		return "DOWNLOAD_DATA";
	case CMD_DOWNLOAD_END:
		return "DOWNLOAD_END";
	default:
		return "UNKNOWN";
	}
}

static void build_basic_response(ByteBuffer *buffer, int success, const char *message)
{
	encode_bool(buffer, 1, success);
	if (message)
		encode_string(buffer, 2, message);
}

static void finalize_response(ByteBuffer *buffer, uint64_t start_ms)
{
	uint64_t end_ms = now_millis();
	uint64_t duration = end_ms > start_ms ? end_ms - start_ms : 0;
	encode_int(buffer, 9, (int64_t)duration);
	encode_int(buffer, 16, (int64_t)end_ms);
}

static void append_supported_commands(ByteBuffer *buffer)
{
	encode_string(buffer, 14, "PING");
	encode_string(buffer, 14, "LIST_FILES");
	encode_string(buffer, 14, "DOWNLOAD_FILE");
	encode_string(buffer, 14, "UPLOAD_FILE");
	encode_string(buffer, 14, "UPLOAD_REQ");
	encode_string(buffer, 14, "DOWNLOAD_REQ");
}

static int clamp_chunk_size(const ServerConfig *config, int32_t requested)
{
	int32_t chunk = requested > 0 ? requested : (int32_t)config->default_chunk_bytes;
	if (chunk < (int32_t)config->min_chunk_bytes)
		chunk = (int32_t)config->min_chunk_bytes;
	if (chunk > (int32_t)config->max_chunk_bytes)
		chunk = (int32_t)config->max_chunk_bytes;
	return chunk;
}

static int combine_relative_path(const char *base, const char *name, char *output, size_t capacity)
{
	if (!name || !*name)
		return -1;
	if (!base || !*base || strcmp(base, "/") == 0)
		return snprintf(output, capacity, "/%s", name) >= (int)capacity ? -1 : 0;
	return snprintf(output, capacity, "%s/%s", base, name) >= (int)capacity ? -1 : 0;
}

static int handle_connect(TcpServer *server, const UnifiedRequest *request, ByteBuffer *response)
{
	(void)request;
	build_basic_response(response, 1, "Connected successfully (Protobuf-only)");
	encode_string(response, 13, "protobuf");
	append_supported_commands(response);
	encode_server_info(response,
		"Protobuf TCP File Server",
		"2.0.0",
		"Protobuf over TCP",
		file_manager_root(),
		100LL * 1024LL * 1024LL,
		server->config.default_chunk_bytes,
		8);
	return 0;
}

static int handle_ping(ByteBuffer *response)
{
	build_basic_response(response, 1, "pong");
	return 0;
}

static int handle_list_files(const UnifiedRequest *request, ByteBuffer *response)
{
	FileInfo *files = NULL;
	size_t count = 0;
	if (file_manager_list(request->path[0] ? request->path : "/", &files, &count) != 0)
	{
		build_basic_response(response, 0, "列出目录失败");
		return -1;
	}
	build_basic_response(response, 1, "列出文件成功");
	for (size_t i = 0; i < count; ++i)
	{
		encode_file_info(response, 3, &files[i]);
	}
	encode_string(response, 12, request->path[0] ? request->path : "/");
	file_manager_free_list(files);
	return 0;
}

static int handle_file_info(const UnifiedRequest *request, ByteBuffer *response)
{
	FileInfo info;
	if (file_manager_get_info(request->path, &info) != 0)
	{
		build_basic_response(response, 0, "获取文件信息失败");
		return -1;
	}
	build_basic_response(response, 1, "文件信息获取成功");
	encode_file_info(response, 3, &info);
	encode_int(response, 10, (int64_t)info.size);
	return 0;
}

static int handle_download_file(const UnifiedRequest *request, ByteBuffer *response)
{
	uint8_t *data = NULL;
	size_t size = 0;
	if (file_manager_read_file(request->path, &data, &size) != 0)
	{
		build_basic_response(response, 0, "文件读取失败");
		return -1;
	}
	build_basic_response(response, 1, "文件下载成功");
	encode_bytes(response, 4, data, size);
	encode_int(response, 10, (int64_t)size);
	free(data);
	return 0;
}

static int handle_upload_file(const UnifiedRequest *request, ByteBuffer *response)
{
	if (!request->has_data || request->data_length == 0)
	{
		build_basic_response(response, 0, "缺少文件数据");
		return -1;
	}
	const char *name = request->name[0] ? request->name : request->session_id;
	if ((!name || !*name) && request->path[0])
	{
		const char *slash = strrchr(request->path, '/');
		if (slash && *(slash + 1))
			name = slash + 1;
	}
	if (!name || !*name)
	{
		build_basic_response(response, 0, "缺少文件名");
		return -1;
	}
	char relative[512];
	if (combine_relative_path(request->path[0] ? request->path : "/", name, relative, sizeof(relative)) != 0)
	{
		build_basic_response(response, 0, "路径构建失败");
		return -1;
	}
	if (file_manager_write_file(relative, request->data, request->data_length) != 0)
	{
		build_basic_response(response, 0, "文件写入失败");
		return -1;
	}
	build_basic_response(response, 1, "文件上传成功");
	encode_string(response, 12, relative);
	encode_int(response, 10, (int64_t)request->data_length);
	return 0;
}

static int handle_delete_file(const UnifiedRequest *request, ByteBuffer *response)
{
	if (file_manager_delete(request->path) != 0)
	{
		build_basic_response(response, 0, "删除失败");
		return -1;
	}
	build_basic_response(response, 1, "删除成功");
	encode_string(response, 12, request->path);
	return 0;
}

static int handle_rename_file(const UnifiedRequest *request, ByteBuffer *response)
{
	const char *target = request->options_new_path[0] ? request->options_new_path : request->new_path;
	if (!target || !*target)
	{
		build_basic_response(response, 0, "缺少目标路径");
		return -1;
	}
	if (file_manager_rename(request->path, target, 0) != 0)
	{
		build_basic_response(response, 0, "重命名失败");
		return -1;
	}
	build_basic_response(response, 1, "重命名成功");
	encode_string(response, 12, target);
	return 0;
}

static int handle_create_directory(const UnifiedRequest *request, ByteBuffer *response)
{
	if (!request->name[0])
	{
		build_basic_response(response, 0, "缺少目录名");
		return -1;
	}
	if (file_manager_create_directory(request->path[0] ? request->path : "/", request->name) != 0)
	{
		build_basic_response(response, 0, "目录创建失败");
		return -1;
	}
	build_basic_response(response, 1, "目录创建成功");
	encode_string(response, 12, request->name);
	return 0;
}

static int handle_upload_req(TcpServer *server, const UnifiedRequest *request, ByteBuffer *response)
{
	if (!request->name[0])
	{
		build_basic_response(response, 0, "缺少文件名");
		return -1;
	}
	char relative[512];
	if (combine_relative_path(request->path[0] ? request->path : "/", request->name, relative, sizeof(relative)) != 0)
	{
		build_basic_response(response, 0, "路径构建失败");
		return -1;
	}
	if (file_manager_ensure_parent_dir(relative) != 0)
	{
		build_basic_response(response, 0, "无法准备目录");
		return -1;
	}
	char absolute[512];
	if (file_manager_get_absolute(relative, absolute, sizeof(absolute)) != 0)
	{
		build_basic_response(response, 0, "获取绝对路径失败");
		return -1;
	}
	FILE *file = fopen(absolute, "wb+");
	if (!file)
	{
		build_basic_response(response, 0, "无法创建文件");
		return -1;
	}
	if (request->file_size > 0)
	{
		if (fseek(file, (long)(request->file_size - 1), SEEK_SET) == 0)
		{
			fputc('\0', file);
			fflush(file);
		}
		rewind(file);
	}
	char session_id[128];
	if (request->session_id[0])
	{
		strncpy(session_id, request->session_id, sizeof(session_id) - 1);
		session_id[sizeof(session_id) - 1] = '\0';
	}
	else if (request->options_session_id[0])
	{
		strncpy(session_id, request->options_session_id, sizeof(session_id) - 1);
		session_id[sizeof(session_id) - 1] = '\0';
	}
	else
	{
		unsigned long long ts = (unsigned long long)now_millis();
		int written = snprintf(session_id, sizeof(session_id), "ul_%llu_", ts);
		if (written < 0)
			written = 0;
		size_t used = (size_t)written;
		if (used >= sizeof(session_id))
			used = sizeof(session_id) - 1;
		size_t remaining = sizeof(session_id) - used - 1;
		if (remaining > 0)
			strncat(session_id, request->name, remaining);
	}
	int32_t chunk_size = clamp_chunk_size(&server->config, request->chunk_size);
	int32_t total_chunks = request->total_chunks > 0 ? request->total_chunks : (int32_t)((request->file_size + chunk_size - 1) / chunk_size);
	UploadSession *session = session_manager_create_upload(session_id, relative, absolute, request->file_size, chunk_size, total_chunks);
	if (!session)
	{
		fclose(file);
		build_basic_response(response, 0, "创建上传会话失败");
		return -1;
	}
	session->handle = file;
	session->bytes_received = 0;
	build_basic_response(response, 1, "上传会话已创建");
	encode_string(response, 17, session->session_id);
	encode_int(response, 18, chunk_size);
	encode_int(response, 7, session->total_chunks);
	encode_int(response, 10, session->file_size);
	return 0;
}

static int handle_upload_data(const UnifiedRequest *request, ByteBuffer *response)
{
	const char *session_id = request->session_id[0] ? request->session_id : request->options_session_id;
	if (!session_id || !*session_id)
	{
		build_basic_response(response, 0, "缺少会话ID");
		return -1;
	}
	UploadSession *session = session_manager_get_upload(session_id);
	if (!session)
	{
		build_basic_response(response, 0, "上传会话不存在");
		return -1;
	}
	session_manager_update_upload_activity(session);
	if (!request->has_data || request->data_length == 0)
	{
		build_basic_response(response, 0, "缺少数据块");
		return -1;
	}
	int32_t chunk_index = request->chunk_index >= 0 ? request->chunk_index : session->received_count;
	if (!session->handle)
	{
		session->handle = fopen(session->absolute_path, "rb+");
		if (!session->handle)
		{
			build_basic_response(response, 0, "无法打开会话文件");
			return -1;
		}
	}
	long offset = (long)((int64_t)chunk_index * session->chunk_size);
	if (fseek(session->handle, offset, SEEK_SET) != 0)
	{
		build_basic_response(response, 0, "定位文件失败");
		return -1;
	}
	if (fwrite(request->data, 1, request->data_length, session->handle) != request->data_length)
	{
		build_basic_response(response, 0, "写入数据失败");
		return -1;
	}
	session_manager_mark_upload_chunk(session, chunk_index, request->data_length);
	build_basic_response(response, 1, "数据块接收成功");
	encode_string(response, 17, session->session_id);
	encode_int(response, 6, chunk_index);
	encode_int(response, 7, session->total_chunks);
	encode_int(response, 10, session->file_size);
	return 0;
}

static int handle_upload_end(const UnifiedRequest *request, ByteBuffer *response)
{
	const char *session_id = request->session_id[0] ? request->session_id : request->options_session_id;
	if (!session_id || !*session_id)
	{
		build_basic_response(response, 0, "缺少会话ID");
		return -1;
	}
	UploadSession *session = session_manager_get_upload(session_id);
	if (!session)
	{
		build_basic_response(response, 0, "上传会话不存在");
		return -1;
	}
	session_manager_update_upload_activity(session);
	if (session->handle)
		fflush(session->handle);
	session_manager_close_upload(session);
	int missing = 0;
	for (int32_t i = 0; i < session->total_chunks; ++i)
	{
		if (!session_manager_is_chunk_marked(session->received_bitmap, i))
		{
			missing = 1;
			break;
		}
	}
	if (missing)
	{
		build_basic_response(response, 0, "存在缺失的数据块");
		return -1;
	}
	FILE *file = fopen(session->absolute_path, "rb");
	int64_t actual_size = 0;
	if (file)
	{
		fseek(file, 0, SEEK_END);
		actual_size = ftell(file);
		fclose(file);
	}
	if (session->file_size > 0 && actual_size != session->file_size)
	{
		build_basic_response(response, 0, "文件大小不匹配");
		return -1;
	}
	char relative_path_copy[512];
	strncpy(relative_path_copy, session->relative_path, sizeof(relative_path_copy) - 1);
	relative_path_copy[sizeof(relative_path_copy) - 1] = '\0';
	int64_t duration_ms = (int64_t)(now_millis() - (session->start_time * 1000LL));
	session_manager_remove_upload(session_id);
	build_basic_response(response, 1, "文件上传成功");
	encode_string(response, 12, relative_path_copy);
	encode_int(response, 10, actual_size);
	encode_int(response, 9, duration_ms);
	return 0;
}

static int handle_download_req(TcpServer *server, UnifiedRequest *request, ByteBuffer *response)
{
	const char *action = request->options_action[0] ? request->options_action : request->operation;
	if (!action || !*action)
	{
		build_basic_response(response, 0, "缺少动作参数");
		return -1;
	}
	FileInfo info;
	if (file_manager_get_info(request->path, &info) != 0 || info.type != FILE_ENTRY_FILE)
	{
		build_basic_response(response, 0, "文件不存在或不可用");
		return -1;
	}
	if (strcmp(action, "start") == 0)
	{
		int chunk_size = clamp_chunk_size(&server->config, request->chunk_size);
		int32_t total_chunks = (int32_t)((info.size + chunk_size - 1) / chunk_size);
		char absolute[512];
		if (file_manager_get_absolute(request->path, absolute, sizeof(absolute)) != 0)
		{
			build_basic_response(response, 0, "路径解析失败");
			return -1;
		}
		DownloadSession *session = session_manager_create_download(request->path, absolute, info.size, chunk_size, total_chunks, request->session_id[0] ? request->session_id : request->options_session_id);
		if (!session)
		{
			build_basic_response(response, 0, "创建下载会话失败");
			return -1;
		}
		build_basic_response(response, 1, "下载会话已创建");
		encode_string(response, 17, session->session_id);
		encode_int(response, 18, session->chunk_size);
		encode_int(response, 7, session->total_chunks);
		encode_int(response, 10, session->file_size);
		encode_bool(response, 5, 0);
		return 0;
	}

	const char *session_id = request->session_id[0] ? request->session_id : request->options_session_id;
	if (!session_id || !*session_id)
	{
		build_basic_response(response, 0, "缺少会话ID");
		return -1;
	}
	DownloadSession *session = session_manager_get_download(session_id);
	if (!session)
	{
		build_basic_response(response, 0, "下载会话不存在");
		return -1;
	}
	session_manager_update_download_activity(session);
	if (strcmp(action, "chunk") == 0)
	{
		int32_t chunk_index = request->chunk_index >= 0 ? request->chunk_index : session->next_chunk;
		if (chunk_index < 0 || chunk_index >= session->total_chunks)
		{
			build_basic_response(response, 0, "分块超出范围");
			return -1;
		}
		if (!session->handle)
		{
			session->handle = fopen(session->absolute_path, "rb");
			if (!session->handle)
			{
				build_basic_response(response, 0, "无法打开文件");
				return -1;
			}
		}
		long offset = (long)((int64_t)chunk_index * session->chunk_size);
		if (fseek(session->handle, offset, SEEK_SET) != 0)
		{
			build_basic_response(response, 0, "定位文件失败");
			return -1;
		}
		size_t buffer_size = (size_t)session->chunk_size;
		uint8_t *buffer = (uint8_t *)malloc(buffer_size);
		if (!buffer)
		{
			build_basic_response(response, 0, "内存不足");
			return -1;
		}
		size_t read_bytes = fread(buffer, 1, buffer_size, session->handle);
		if (read_bytes == 0)
		{
			free(buffer);
			build_basic_response(response, 1, "已达文件末尾");
			encode_bool(response, 5, 1);
			encode_int(response, 6, chunk_index);
			encode_int(response, 7, session->total_chunks);
			return 0;
		}
		session_manager_mark_download_chunk(session, chunk_index, read_bytes);
		build_basic_response(response, 1, "块获取成功");
		encode_bytes(response, 4, buffer, read_bytes);
		encode_int(response, 6, chunk_index);
		encode_int(response, 7, session->total_chunks);
		encode_int(response, 10, session->file_size);
		free(buffer);
		return 0;
	}
	if (strcmp(action, "finish") == 0)
	{
		int64_t duration_ms = (int64_t)(now_millis() - (session->start_time * 1000LL));
		int64_t bytes_sent = session->bytes_sent;
		session_manager_remove_download(session_id);
		build_basic_response(response, 1, "下载完成");
		encode_int(response, 10, bytes_sent);
		encode_int(response, 9, duration_ms);
		return 0;
	}
	if (strcmp(action, "abort") == 0)
	{
		session_manager_remove_download(session_id);
		build_basic_response(response, 1, "下载已中止");
		return 0;
	}
	build_basic_response(response, 0, "未知的下载动作");
	return -1;
}

static int handle_disconnect(ByteBuffer *response)
{
	build_basic_response(response, 1, "Disconnect acknowledged");
	return 0;
}

static int process_command(TcpServer *server, UnifiedRequest *request, uint8_t command, ByteBuffer *response)
{
	switch (command)
	{
	case CMD_CONNECT:
		return handle_connect(server, request, response);
	case CMD_PING:
		return handle_ping(response);
	case CMD_LIST_FILES:
		return handle_list_files(request, response);
	case CMD_FILE_INFO:
		return handle_file_info(request, response);
	case CMD_DOWNLOAD_FILE:
		return handle_download_file(request, response);
	case CMD_UPLOAD_FILE:
		return handle_upload_file(request, response);
	case CMD_DELETE_FILE:
		return handle_delete_file(request, response);
	case CMD_RENAME_FILE:
		return handle_rename_file(request, response);
	case CMD_CREATE_DIR:
		return handle_create_directory(request, response);
	case CMD_UPLOAD_REQ:
		return handle_upload_req(server, request, response);
	case CMD_UPLOAD_DATA:
		return handle_upload_data(request, response);
	case CMD_UPLOAD_END:
		return handle_upload_end(request, response);
	case CMD_DOWNLOAD_REQ:
		return handle_download_req(server, request, response);
	case CMD_DISCONNECT:
		return handle_disconnect(response);
	default:
		build_basic_response(response, 0, "不支持的命令");
		return -1;
	}
}

static int send_frame(socket_handle sock, uint8_t command, uint16_t sequence, const ByteBuffer *payload)
{
	uint32_t data_length = payload ? (uint32_t)payload->length : 0;
	ByteBuffer frame;
	byte_buffer_init(&frame, data_length + 16);
	if (!frame.data)
		return -1;
	byte_buffer_append_byte(&frame, 0xAA);
	byte_buffer_append_byte(&frame, 0x55);
	byte_buffer_append_byte(&frame, (uint8_t)(data_length & 0xFF));
	byte_buffer_append_byte(&frame, (uint8_t)((data_length >> 8) & 0xFF));
	byte_buffer_append_byte(&frame, (uint8_t)((data_length >> 16) & 0xFF));
	byte_buffer_append_byte(&frame, (uint8_t)((data_length >> 24) & 0xFF));
	byte_buffer_append_byte(&frame, (uint8_t)(sequence & 0xFF));
	byte_buffer_append_byte(&frame, (uint8_t)((sequence >> 8) & 0xFF));
	byte_buffer_append_byte(&frame, command);
	byte_buffer_append_byte(&frame, FORMAT_PROTOBUF);
	if (payload && payload->length > 0)
		byte_buffer_append(&frame, payload->data, payload->length);
	uint8_t crc = crc8_compute(frame.data + 2, frame.length - 2);
	byte_buffer_append_byte(&frame, crc);
	byte_buffer_append_byte(&frame, 0x55);
	byte_buffer_append_byte(&frame, 0xAA);
	int result = send_all(sock, frame.data, frame.length);
	byte_buffer_free(&frame);
	return result;
}

static int receive_frame(socket_handle sock, uint8_t *command, uint8_t *format, uint16_t *sequence, uint8_t **payload, size_t *payload_length)
{
	uint8_t header[10];
	if (read_exact(sock, header, 2) != 0)
		return -1;
	while (!(header[0] == 0xAA && header[1] == 0x55))
	{
		header[0] = header[1];
		if (read_exact(sock, header + 1, 1) != 0)
			return -1;
	}
	if (read_exact(sock, header + 2, 8) != 0)
		return -1;
	uint32_t data_length = (uint32_t)header[2] | ((uint32_t)header[3] << 8) | ((uint32_t)header[4] << 16) | ((uint32_t)header[5] << 24);
	*sequence = (uint16_t)header[6] | ((uint16_t)header[7] << 8);
	*command = header[8];
	*format = header[9];
	if (data_length > 16 * 1024 * 1024)
		return -1;
	uint8_t *data = NULL;
	if (data_length > 0)
	{
		data = (uint8_t *)malloc(data_length);
		if (!data)
			return -1;
		if (read_exact(sock, data, data_length) != 0)
		{
			free(data);
			return -1;
		}
	}
	uint8_t crc = 0;
	if (read_exact(sock, &crc, 1) != 0)
	{
		free(data);
		return -1;
	}
	uint8_t trailer[2];
	if (read_exact(sock, trailer, 2) != 0)
	{
		free(data);
		return -1;
	}
	uint8_t expected_crc = crc8_update(0, header + 2, 8);
	if (data_length > 0)
		expected_crc = crc8_update(expected_crc, data, data_length);
	if (crc != expected_crc)
	{
		free(data);
		return -1;
	}
	if (!(trailer[0] == 0x55 && trailer[1] == 0xAA))
	{
		free(data);
		return -1;
	}
	*payload = data;
	*payload_length = data_length;
	return 0;
}

static void *client_thread(void *context)
{
	ClientContext *client = (ClientContext *)context;
	LOG_INFO(SERVER_TAG, "客户端连接: %s", client->address);
	while (!g_should_stop)
	{
		uint8_t command = 0;
		uint8_t format = 0;
		uint16_t sequence = 0;
		uint8_t *payload = NULL;
		size_t payload_length = 0;
		if (receive_frame(client->socket, &command, &format, &sequence, &payload, &payload_length) != 0)
			break;
		if (format != FORMAT_PROTOBUF)
		{
			ByteBuffer error_payload;
			byte_buffer_init(&error_payload, 128);
			build_basic_response(&error_payload, 0, "仅支持Protobuf格式");
			send_frame(client->socket, command, sequence, &error_payload);
			byte_buffer_free(&error_payload);
			free(payload);
			continue;
		}
		UnifiedRequest request;
		if (decode_unified_request(payload, payload_length, &request) != 0)
		{
			ByteBuffer error_payload;
			byte_buffer_init(&error_payload, 128);
			build_basic_response(&error_payload, 0, "请求解析失败");
			send_frame(client->socket, command, sequence, &error_payload);
			byte_buffer_free(&error_payload);
			free(payload);
			continue;
		}
		free(payload);
		uint64_t start_ms = now_millis();
		ByteBuffer response_payload;
		byte_buffer_init(&response_payload, 256);
		int result = process_command(client->server, &request, command, &response_payload);
		finalize_response(&response_payload, start_ms);
		send_frame(client->socket, command, sequence, &response_payload);
		byte_buffer_free(&response_payload);
		unified_request_clear(&request);
		if (result == 0 && command == CMD_DISCONNECT)
			break;
	}
	platform_close_socket(client->socket);
	LOG_INFO(SERVER_TAG, "客户端离线: %s", client->address);
	free(client);
	return NULL;
}

int tcp_server_run(const ServerConfig *config)
{
	TcpServer server;
	server.config = *config;
	server.listen_socket = (socket_handle) -1;
	server.running = 1;
	if (platform_initialize() != 0)
	{
		LOG_ERROR(SERVER_TAG, "平台初始化失败");
		return -1;
	}
	if (file_manager_init(config->root_dir) != 0)
	{
		LOG_ERROR(SERVER_TAG, "文件管理初始化失败");
		return -1;
	}
	session_manager_init(config->session_timeout_seconds);

	server.listen_socket = socket(AF_INET, SOCK_STREAM, 0);
	if (server.listen_socket < 0)
	{
		LOG_ERROR(SERVER_TAG, "创建Socket失败: %s", platform_error_message(platform_last_error()));
		return -1;
	}
	platform_set_reuse(server.listen_socket);

	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons((uint16_t)config->port);
#ifdef _WIN32
	if (strcmp(config->host, "0.0.0.0") == 0)
	{
		addr.sin_addr.s_addr = INADDR_ANY;
	}
	else
	{
		addr.sin_addr.s_addr = inet_addr(config->host);
		if (addr.sin_addr.s_addr == INADDR_NONE)
		{
			LOG_ERROR(SERVER_TAG, "无效的监听地址: %s", config->host);
			platform_close_socket(server.listen_socket);
			return -1;
		}
	}
#else
	if (strcmp(config->host, "0.0.0.0") == 0)
	{
		addr.sin_addr.s_addr = INADDR_ANY;
	}
	else if (inet_pton(AF_INET, config->host, &addr.sin_addr) != 1)
	{
		LOG_ERROR(SERVER_TAG, "无效的监听地址: %s", config->host);
		platform_close_socket(server.listen_socket);
		return -1;
	}
#endif
	if (bind(server.listen_socket, (struct sockaddr *)&addr, sizeof(addr)) != 0)
	{
		LOG_ERROR(SERVER_TAG, "绑定失败: %s", platform_error_message(platform_last_error()));
		platform_close_socket(server.listen_socket);
		return -1;
	}
	if (listen(server.listen_socket, 16) != 0)
	{
		LOG_ERROR(SERVER_TAG, "监听失败: %s", platform_error_message(platform_last_error()));
		platform_close_socket(server.listen_socket);
		return -1;
	}

	signal(SIGINT, handle_signal);
#ifndef _WIN32
	signal(SIGTERM, handle_signal);
#endif

	LOG_INFO(SERVER_TAG, "服务器已启动，监听 %s:%d", config->host, config->port);
	server_config_print(config);

	while (!g_should_stop)
	{
		struct sockaddr_in client_addr;
		socklen_t client_len = sizeof(client_addr);
		socket_handle client_socket = accept(server.listen_socket, (struct sockaddr *)&client_addr, &client_len);
		if (client_socket < 0)
		{
			if (g_should_stop)
				break;
			LOG_WARN(SERVER_TAG, "接受连接失败: %s", platform_error_message(platform_last_error()));
			continue;
		}
		ClientContext *context = (ClientContext *)calloc(1, sizeof(ClientContext));
		if (!context)
		{
			platform_close_socket(client_socket);
			continue;
		}
		context->server = &server;
		context->socket = client_socket;
		context->sequence = 0;
		const char *addr_str = inet_ntoa(client_addr.sin_addr);
		strncpy(context->address, addr_str ? addr_str : "unknown", sizeof(context->address) - 1);
		thread_handle thread;
		if (platform_create_thread(&thread, client_thread, context) != 0)
		{
			platform_close_socket(client_socket);
			free(context);
			continue;
		}
		platform_detach_thread(thread);
		session_manager_tick();
	}

	g_should_stop = 1;
	if (server.listen_socket >= 0)
		platform_close_socket(server.listen_socket);
	session_manager_shutdown();
	file_manager_shutdown();
	platform_cleanup();
	LOG_INFO(SERVER_TAG, "服务器已退出");
	return 0;
}
