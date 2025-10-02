#include <rtthread.h>
#define DBG_TAG "tcp.server"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <dfs_posix.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "common/server_config.h"
#include "protocol/frame_codec.h"
#include "protocol/unified_codec.h"
#include "core/operation_dispatcher.h"

typedef struct
{
	server_context_t *context;
	int client_fd;
	struct sockaddr_in client_addr;
} tcp_worker_param_t;

static void response_release(unified_response_t *resp)
{
	if (!resp)
	{
		return;
	}
	if (resp->files)
	{
		rt_free(resp->files);
		resp->files = RT_NULL;
	}
	if (resp->data)
	{
		rt_free(resp->data);
		resp->data = RT_NULL;
	}
}

static void send_error_frame(int fd, uint16_t sequence, uint8_t command, const char *message)
{
	frame_packet_t frame;
	memset(&frame, 0, sizeof(frame));
	frame.sequence = sequence;
	frame.command = command;
	frame.format = FRAME_FORMAT_PROTOBUF;
	unified_response_t temp;
	memset(&temp, 0, sizeof(temp));
	temp.success = 0;
	strncpy(temp.message, message, sizeof(temp.message) - 1);
	uint8_t *payload = RT_NULL;
	rt_size_t payload_len = 0;
	if (unified_response_encode(&temp, &payload, &payload_len) != RT_EOK)
	{
		return;
	}
	frame.data = payload;
	frame.data_length = payload_len;
	uint8_t *raw = RT_NULL;
	rt_size_t raw_len = 0;
	if (frame_packet_encode(&frame, &raw, &raw_len) == RT_EOK)
	{
		send(fd, raw, raw_len, 0);
	}
	if (raw)
	{
		rt_free(raw);
	}
	if (payload)
	{
		rt_free(payload);
	}
}

/**
 * @brief 解析并处理一帧业务数据，完成请求 -> 响应的闭环。
 */
static void process_frame(server_context_t *context, int fd, frame_packet_t *frame)
{
	if (frame->format != FRAME_FORMAT_PROTOBUF)
	{
		send_error_frame(fd, frame->sequence, frame->command, "仅支持Protobuf格式");
		return;
	}
	unified_request_t request;
	if (unified_request_decode(frame->data, frame->data_length, &request) != RT_EOK)
	{
		send_error_frame(fd, frame->sequence, frame->command, "请求解码失败");
		return;
	}
	unified_response_t response;
	memset(&response, 0, sizeof(response));
	response.chunk_index = -1;
	response.total_chunks = -1;
	response.progress_percent = -1;
	response.file_size = -1;
	rt_err_t ret = dispatcher_handle_request(context, &request, &response);
	if (request.data)
	{
		rt_free(request.data);
	}
	frame_packet_t reply;
	memset(&reply, 0, sizeof(reply));
	reply.sequence = frame->sequence;
	reply.command = frame->command;
	reply.format = FRAME_FORMAT_PROTOBUF;
	uint8_t *payload = RT_NULL;
	rt_size_t payload_len = 0;
	if (unified_response_encode(&response, &payload, &payload_len) != RT_EOK)
	{
		send_error_frame(fd, frame->sequence, frame->command, "响应编码失败");
		response_release(&response);
		return;
	}
	response_release(&response);
	reply.data = payload;
	reply.data_length = payload_len;
	uint8_t *raw = RT_NULL;
	rt_size_t raw_len = 0;
	if (frame_packet_encode(&reply, &raw, &raw_len) == RT_EOK)
	{
		send(fd, raw, raw_len, 0);
	}
	if (raw)
	{
		rt_free(raw);
	}
	if (payload)
	{
		rt_free(payload);
	}
}

/**
 * @brief 每个客户端连接对应的工作线程，负责收取数据并驱动帧解析。
 */
static void tcp_worker_entry(void *parameter)
{
	tcp_worker_param_t *param = (tcp_worker_param_t *)parameter;
	int fd = param->client_fd;
	server_context_t *context = param->context;
	uint8_t *buffer = (uint8_t *)rt_malloc(SERVER_RECV_BUFFER_SIZE);
	if (!buffer)
	{
		close(fd);
		rt_free(param);
		return;
	}
	rt_size_t buffered = 0;
	while (1)
	{
		int received = recv(fd, buffer + buffered, SERVER_RECV_BUFFER_SIZE - buffered, 0);
		if (received <= 0)
		{
			break;
		}
		buffered += received;
		while (buffered > 0)
		{
			rt_size_t consumed = 0;
			frame_packet_t *frame = RT_NULL;
			rt_err_t ret = frame_packet_decode(buffer, buffered, &consumed, &frame);
			if (ret == RT_EOK)
			{
				process_frame(context, fd, frame);
				frame_packet_destroy(frame);
				if (consumed < buffered)
				{
					memmove(buffer, buffer + consumed, buffered - consumed);
				}
				buffered -= consumed;
				continue;
			}
			else if (ret == -RT_TRY_AGAIN)
			{
				if (consumed > 0)
				{
					if (consumed < buffered)
					{
						memmove(buffer, buffer + consumed, buffered - consumed);
					}
					buffered -= consumed;
					continue;
				}
				break;
			}
			else if (ret == -RT_EEMPTY)
			{
				break;
			}
			else
			{
				if (consumed > 0 && consumed <= buffered)
				{
					if (consumed < buffered)
					{
						memmove(buffer, buffer + consumed, buffered - consumed);
					}
					buffered -= consumed;
				}
				break;
			}
		}
		if (buffered >= SERVER_RECV_BUFFER_SIZE)
		{
			buffered = 0;
		}
	}
	rt_free(buffer);
	close(fd);
	rt_free(param);
}

/**
 * @brief 启动监听流程，接受连接并分发给工作线程。
 */
rt_err_t tcp_server_start(server_context_t *context)
{
	int server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (server_fd < 0)
	{
		LOG_E("create socket failed");
		return -RT_ERROR;
	}
	int reuse = 1;
	setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(context->listen_port);
	addr.sin_addr.s_addr = INADDR_ANY;
	if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0)
	{
		LOG_E("bind failed");
		close(server_fd);
		return -RT_ERROR;
	}
	if (listen(server_fd, SERVER_LISTEN_BACKLOG) < 0)
	{
		LOG_E("listen failed");
		close(server_fd);
		return -RT_ERROR;
	}
	LOG_I("TCP server listening on %d", context->listen_port);
	while (1)
	{
		struct sockaddr_in client_addr;
		socklen_t len = sizeof(client_addr);
		int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &len);
		if (client_fd < 0)
		{
			continue;
		}
		tcp_worker_param_t *param = (tcp_worker_param_t *)rt_malloc(sizeof(tcp_worker_param_t));
		if (!param)
		{
			close(client_fd);
			continue;
		}
		param->context = context;
		param->client_fd = client_fd;
		memcpy(&param->client_addr, &client_addr, sizeof(client_addr));
		rt_thread_t tid = rt_thread_create("tcp_cli",
			tcp_worker_entry,
			param,
			SERVER_WORKER_STACK_SIZE,
			SERVER_WORKER_PRIORITY,
			10);
		if (!tid)
		{
			rt_free(param);
			close(client_fd);
			continue;
		}
		rt_thread_startup(tid);
	}
	close(server_fd);
	return RT_EOK;
}
