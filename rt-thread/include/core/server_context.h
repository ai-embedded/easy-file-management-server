/**
 * @file server_context.h
 * @brief 描述 TCP 服务端运行时上下文，集中管理配置、会话与同步资源。
 */

#ifndef SERVER_CONTEXT_H__
#define SERVER_CONTEXT_H__

#include <rtthread.h>
#include <stdint.h>
#include "protocol/unified_message.h"

typedef struct transfer_session
{
	struct transfer_session *next;
	char session_id[64];
	char path[256];
	char filename[128];
	int32_t chunk_size;
	int32_t total_chunks;
	int64_t file_size;
	int32_t next_chunk;
	int64_t bytes_done;
	int is_upload;
	int direct_fd;
} transfer_session_t;

typedef struct
{
	char root_path[256];
	int listen_port;
	int chunk_default;
	int chunk_min;
	int chunk_max;
	transfer_session_t *session_head;
	rt_mutex_t session_lock;
} server_context_t;

rt_err_t server_context_init(server_context_t *context);
void server_context_deinit(server_context_t *context);
transfer_session_t *server_context_add_session(server_context_t *context, const transfer_session_t *seed);
transfer_session_t *server_context_find_session(server_context_t *context, const char *session_id);
void server_context_remove_session(server_context_t *context, const char *session_id);

#endif /* SERVER_CONTEXT_H__ */

