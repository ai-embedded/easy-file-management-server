#include <rtthread.h>
#define DBG_TAG "tcp.dispatch"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include "common/server_config.h"
#include "core/operation_dispatcher.h"
#include "protocol/unified_codec.h"
#include "storage/file_service.h"

static void fill_server_info(server_context_t *context, unified_response_t *response)
{
	strncpy(response->server_info.name, "RT-Thread TCP File Server", sizeof(response->server_info.name) - 1);
	strncpy(response->server_info.version, "1.0.0", sizeof(response->server_info.version) - 1);
	strncpy(response->server_info.protocol, "Protobuf over TCP", sizeof(response->server_info.protocol) - 1);
	strncpy(response->server_info.root_dir, context->root_path, sizeof(response->server_info.root_dir) - 1);
	response->server_info.max_file_size = 100 * 1024 * 1024;
	response->server_info.chunk_size = context->chunk_default;
	response->server_info.concurrent_ops = SERVER_MAX_TRANSFER_SESSIONS;
}

static void response_set_message(unified_response_t *response, const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vsnprintf(response->message, sizeof(response->message), fmt, args);
	va_end(args);
}

static void transfer_session_to_response(const transfer_session_t *session, unified_response_t *response)
{
	if (!session || !response)
	{
		return;
	}
	strncpy(response->session_id, session->session_id, sizeof(response->session_id) - 1);
	response->accepted_chunk_size = session->chunk_size;
	response->total_chunks = session->total_chunks;
	response->file_size = session->file_size;
}

static int normalize_chunk_size(server_context_t *context, int requested)
{
	int size = requested > 0 ? requested : context->chunk_default;
	if (size < context->chunk_min)
	{
		size = context->chunk_min;
	}
	if (size > context->chunk_max)
	{
		size = context->chunk_max;
	}
	return size;
}

/**
 * @brief 处理 CONNECT 请求，返回服务器信息。
 */
static rt_err_t handle_connect(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	RT_UNUSED(request);
	response->success = 1;
	fill_server_info(context, response);
	response_set_message(response, "连接成功");
 	return RT_EOK;
}

static rt_err_t handle_ping(unified_response_t *response)
{
	response->success = 1;
	response_set_message(response, "pong");
	return RT_EOK;
}

/**
 * @brief 处理 LIST_FILES，列出目标目录内容。
 */
static rt_err_t handle_list(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	file_info_t *list = RT_NULL;
	int count = 0;
	char msg[64] = {0};
	if (file_service_list(context, request->path, &list, &count, msg, sizeof(msg)) != RT_EOK)
	{
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "列目录失败");
		return -RT_ERROR;
	}
	response->files = list;
	response->file_count = count;
	response->success = 1;
	response_set_message(response, msg);
	return RT_EOK;
}

static rt_err_t handle_file_info(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	file_info_t *info = (file_info_t *)rt_malloc(sizeof(file_info_t));
	if (!info)
	{
		return -RT_ENOMEM;
	}
	char msg[64] = {0};
	if (file_service_info(context, request->path, info, msg, sizeof(msg)) != RT_EOK)
	{
		rt_free(info);
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "获取信息失败");
		return -RT_ERROR;
	}
	response->files = info;
	response->file_count = 1;
	response->success = 1;
	response->file_size = info->size;
	response_set_message(response, msg);
	return RT_EOK;
}

static rt_err_t handle_delete(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	char msg[64] = {0};
	if (file_service_delete(context, request->path, msg, sizeof(msg)) != RT_EOK)
	{
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "删除失败");
		return -RT_ERROR;
	}
	response->success = 1;
	response_set_message(response, msg);
	return RT_EOK;
}

static rt_err_t handle_rename(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	const char *target = request->target[0] ? request->target : request->options.session_id;
	char msg[64] = {0};
	if (!target)
	{
		response->success = 0;
		response_set_message(response, "缺少目标路径");
		return -RT_ERROR;
	}
	if (file_service_rename(context, request->path, target, msg, sizeof(msg)) != RT_EOK)
	{
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "重命名失败");
		return -RT_ERROR;
	}
	response->success = 1;
	response_set_message(response, msg);
	return RT_EOK;
}

static rt_err_t handle_create_dir(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	char msg[64] = {0};
	const char *name = request->name[0] ? request->name : request->target;
	if (!name || !name[0])
	{
		response->success = 0;
		response_set_message(response, "缺少目录名");
		return -RT_ERROR;
	}
	if (file_service_create_dir(context, request->path, name, msg, sizeof(msg)) != RT_EOK)
	{
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "目录创建失败");
		return -RT_ERROR;
	}
	response->success = 1;
	response_set_message(response, msg);
	return RT_EOK;
}

static rt_err_t handle_download(server_context_t *context, const unified_request_t *request, unified_response_t *response)
{
	char msg[64] = {0};
	uint8_t *data = RT_NULL;
	int64_t file_size = 0;
	int32_t total_chunks = 0;
	int32_t chunk_index = request->chunk_index >= 0 ? request->chunk_index : 0;
	if (file_service_read_chunk(context, request->path, request->chunk_size, chunk_index,
				&data, &response->data_length, &file_size, &total_chunks, msg, sizeof(msg)) != RT_EOK)
	{
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "读取失败");
		return -RT_ERROR;
	}
	response->data = data;
	response->file_size = file_size;
	response->chunk_index = chunk_index;
	response->total_chunks = total_chunks;
	response->is_chunk = (total_chunks > 1);
	response->success = 1;
	response_set_message(response, msg);
	return RT_EOK;
}

static const char *choose_session_id(const unified_request_t *request)
{
	if (request->options.session_id[0])
	{
		return request->options.session_id;
	}
	if (request->target[0])
	{
		return request->target;
	}
	return RT_NULL;
}

/**
 * @brief 处理 DOWNLOAD_REQ，涵盖 start/chunk/finish 等动作。
 */
static rt_err_t handle_download_req(server_context_t *context, const unified_request_t *request,
				unified_response_t *response)
{
	const char *action = request->options.action[0] ? request->options.action : "start";
	if (strcmp(action, "start") == 0)
	{
		transfer_session_t seed;
		memset(&seed, 0, sizeof(seed));
		strncpy(seed.path, request->path, sizeof(seed.path) - 1);
		strncpy(seed.filename, request->name, sizeof(seed.filename) - 1);
		if (!seed.filename[0] && request->path[0])
		{
			const char *slash = strrchr(request->path, '/');
			const char *basename = slash ? slash + 1 : request->path;
			strncpy(seed.filename, basename, sizeof(seed.filename) - 1);
		}
		seed.chunk_size = normalize_chunk_size(context, request->chunk_size > 0 ? request->chunk_size : request->options.chunk_size);
		seed.file_size = -1;
		seed.is_upload = 0;
		snprintf(seed.session_id, sizeof(seed.session_id), "dl_%u", rt_tick_get());
		transfer_session_t *session = server_context_add_session(context, &seed);
		if (!session)
		{
			response->success = 0;
			response_set_message(response, "创建下载会话失败");
			return -RT_ENOMEM;
		}
		uint8_t *dummy = RT_NULL;
		rt_size_t dummy_len = 0;
		int64_t file_size = 0;
		int32_t total_chunks = 0;
		char msg[64] = {0};
		if (file_service_read_chunk(context, request->path, session->chunk_size, 0,
				&dummy, &dummy_len, &file_size, &total_chunks, msg, sizeof(msg)) != RT_EOK)
		{
			server_context_remove_session(context, session->session_id);
			if (dummy)
			{
				rt_free(dummy);
			}
			response->success = 0;
			response_set_message(response, msg[0] ? msg : "文件读取失败");
			return -RT_ERROR;
		}
		if (dummy)
		{
			rt_free(dummy);
		}
		session->file_size = file_size;
		session->total_chunks = total_chunks;
		response->success = 1;
		transfer_session_to_response(session, response);
		response->supports_resume = 1;
		response_set_message(response, "下载会话已创建");
		return RT_EOK;
	}
	else if (strcmp(action, "chunk") == 0)
	{
		const char *session_id = choose_session_id(request);
		if (!session_id)
		{
			response->success = 0;
			response_set_message(response, "缺少会话标识");
			return -RT_ERROR;
		}
		transfer_session_t *session = server_context_find_session(context, session_id);
		if (!session)
		{
			response->success = 0;
			response_set_message(response, "会话不存在");
			return -RT_ERROR;
		}
		char msg[64] = {0};
		uint8_t *data = RT_NULL;
		rt_size_t length = 0;
		int64_t file_size = 0;
		int32_t total_chunks = 0;
		int32_t chunk_index = request->chunk_index >= 0 ? request->chunk_index : request->options.chunk_index;
		if (chunk_index < 0)
		{
			chunk_index = session->next_chunk;
		}
		const char *path = request->path[0] ? request->path : session->path;
		if (file_service_read_chunk(context, path, session->chunk_size, chunk_index,
				&data, &length, &file_size, &total_chunks, msg, sizeof(msg)) != RT_EOK)
		{
			response->success = 0;
			response_set_message(response, msg[0] ? msg : "读取失败");
			return -RT_ERROR;
		}
		session->next_chunk = chunk_index + 1;
		session->bytes_done += length;
		response->success = 1;
		response->data = data;
		response->data_length = length;
		response->chunk_index = chunk_index;
		response->total_chunks = total_chunks;
		response->file_size = file_size;
		response->is_chunk = 1;
		response->progress_percent = (file_size > 0) ? (int)((session->bytes_done * 100) / file_size) : 0;
		strncpy(response->session_id, session->session_id, sizeof(response->session_id) - 1);
		response_set_message(response, msg);
		return RT_EOK;
	}
	else if (strcmp(action, "finish") == 0 || strcmp(action, "end") == 0)
	{
		const char *session_id = choose_session_id(request);
		if (session_id)
		{
			transfer_session_t *session = server_context_find_session(context, session_id);
			if (session && session->direct_fd >= 0)
			{
				close(session->direct_fd);
				session->direct_fd = -1;
			}
			server_context_remove_session(context, session_id);
		}
		response->success = 1;
		response->done_flag = 1;
		response_set_message(response, "下载结束");
		return RT_EOK;
	}
	response->success = 0;
	response_set_message(response, "未知下载动作");
	return -RT_ERROR;
}

/**
 * @brief 初始化上传会话，分配文件、限制块参数。
 */
static rt_err_t handle_upload_req(server_context_t *context, const unified_request_t *request,
				unified_response_t *response)
{
	if (!request->name[0])
	{
		response->success = 0;
		response_set_message(response, "缺少文件名");
		return -RT_ERROR;
	}
	transfer_session_t seed;
	memset(&seed, 0, sizeof(seed));
	strncpy(seed.path, request->path, sizeof(seed.path) - 1);
	strncpy(seed.filename, request->name, sizeof(seed.filename) - 1);
	seed.chunk_size = normalize_chunk_size(context, request->chunk_size > 0 ? request->chunk_size : request->options.chunk_size);
	seed.total_chunks = request->total_chunks > 0 ? request->total_chunks : request->options.total_chunks;
	seed.file_size = request->file_size > 0 ? request->file_size : -1;
	seed.is_upload = 1;
	seed.direct_fd = -1;
	if (request->options.session_id[0])
	{
		strncpy(seed.session_id, request->options.session_id, sizeof(seed.session_id) - 1);
	}
	else
	{
		snprintf(seed.session_id, sizeof(seed.session_id), "ul_%u", rt_tick_get());
	}
	transfer_session_t *session = server_context_add_session(context, &seed);
	if (!session)
	{
		response->success = 0;
		response_set_message(response, "创建上传会话失败");
		return -RT_ENOMEM;
	}
	char msg[64] = {0};
	if (file_service_prepare_upload(context, session, msg, sizeof(msg)) != RT_EOK)
	{
		server_context_remove_session(context, session->session_id);
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "初始化失败");
		return -RT_ERROR;
	}
	response->success = 1;
	transfer_session_to_response(session, response);
	response->supports_resume = 1;
	response_set_message(response, msg);
	return RT_EOK;
}

/**
 * @brief 接收上传过程中的实际数据块，立即写入文件。
 */
static rt_err_t handle_upload_data(server_context_t *context, const unified_request_t *request,
				unified_response_t *response)
{
	RT_UNUSED(context);
	const char *session_id = choose_session_id(request);
	if (!session_id)
	{
		response->success = 0;
		response_set_message(response, "缺少会话标识");
		return -RT_ERROR;
	}
	transfer_session_t *session = server_context_find_session(context, session_id);
	if (!session)
	{
		response->success = 0;
		response_set_message(response, "会话不存在");
		return -RT_ERROR;
	}
	if (!request->data || request->data_length == 0)
	{
		response->success = 0;
		response_set_message(response, "缺少数据块");
		return -RT_ERROR;
	}
	char msg[64] = {0};
	int32_t chunk_index = request->chunk_index >= 0 ? request->chunk_index : request->options.chunk_index;
	if (chunk_index < 0)
	{
		chunk_index = session->next_chunk;
	}
	if (file_service_write_chunk(session, chunk_index, request->data, request->data_length, msg, sizeof(msg)) != RT_EOK)
	{
		response->success = 0;
		response_set_message(response, msg[0] ? msg : "写入失败");
		return -RT_ERROR;
	}
	response->success = 1;
	response->chunk_index = chunk_index;
	response->total_chunks = session->total_chunks;
	response->file_size = session->file_size;
	strncpy(response->session_id, session->session_id, sizeof(response->session_id) - 1);
	response_set_message(response, msg);
	return RT_EOK;
}

/**
 * @brief 收尾上传会话，关闭句柄并释放资源。
 */
static rt_err_t handle_upload_end(server_context_t *context, const unified_request_t *request,
				unified_response_t *response)
{
	const char *session_id = choose_session_id(request);
	if (!session_id)
	{
		response->success = 0;
		response_set_message(response, "缺少会话标识");
		return -RT_ERROR;
	}
	transfer_session_t *session = server_context_find_session(context, session_id);
	if (!session)
	{
		response->success = 0;
		response_set_message(response, "会话不存在");
		return -RT_ERROR;
	}
	if (session->direct_fd >= 0)
	{
		close(session->direct_fd);
		session->direct_fd = -1;
	}
	server_context_remove_session(context, session_id);
	response->success = 1;
	response->done_flag = 1;
	response_set_message(response, "上传完成");
	return RT_EOK;
}

rt_err_t dispatcher_handle_request(server_context_t *context,
				const unified_request_t *request,
				unified_response_t *response)
{
	if (!context || !request || !response)
	{
		return -RT_ERROR;
	}
	response->chunk_index = -1;
	response->total_chunks = -1;
	response->progress_percent = -1;
	switch (request->operation)
	{
	case OP_CONNECT:
		return handle_connect(context, request, response);
	case OP_PING:
		return handle_ping(response);
	case OP_LIST_FILES:
		return handle_list(context, request, response);
	case OP_FILE_INFO:
		return handle_file_info(context, request, response);
	case OP_DELETE_FILE:
		return handle_delete(context, request, response);
	case OP_RENAME_FILE:
		return handle_rename(context, request, response);
	case OP_CREATE_DIR:
		return handle_create_dir(context, request, response);
	case OP_DOWNLOAD_FILE:
		return handle_download(context, request, response);
	case OP_DOWNLOAD_REQ:
		return handle_download_req(context, request, response);
	case OP_UPLOAD_REQ:
		return handle_upload_req(context, request, response);
	case OP_UPLOAD_DATA:
		return handle_upload_data(context, request, response);
	case OP_UPLOAD_END:
		return handle_upload_end(context, request, response);
	default:
		response->success = 0;
		response_set_message(response, "未知指令:%d", request->operation);
		return -RT_ERROR;
	}
}
