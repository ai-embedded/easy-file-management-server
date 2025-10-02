#include <rtthread.h>
#include <rtdbg.h>
#include <string.h>
#include <stdlib.h>
#include "common/server_config.h"
#include "core/server_context.h"
#include <dfs_posix.h>

/**
 * @brief 初始化服务器上下文，配置根路径、默认参数以及会话锁。
 */
rt_err_t server_context_init(server_context_t *context)
{
	if (!context)
	{
		return -RT_ERROR;
	}

	memset(context, 0, sizeof(*context));
	context->listen_port = SERVER_DEFAULT_PORT;
	context->chunk_default = SERVER_DEFAULT_CHUNK_SIZE;
	context->chunk_min = SERVER_MIN_CHUNK_SIZE;
	context->chunk_max = SERVER_MAX_CHUNK_SIZE;
	strncpy(context->root_path, SERVER_ROOT_PATH, sizeof(context->root_path) - 1);
	context->session_lock = rt_mutex_create("ts_lock", RT_IPC_FLAG_PRIO);
	if (!context->session_lock)
	{
		return -RT_ENOMEM;
	}
	return RT_EOK;
}

/**
 * @brief 释放上下文资源，关闭剩余会话并销毁互斥量。
 */
void server_context_deinit(server_context_t *context)
{
	if (!context)
	{
		return;
	}

	if (context->session_lock)
	{
		rt_mutex_take(context->session_lock, RT_WAITING_FOREVER);
	}

	transfer_session_t *node = context->session_head;
	while (node)
	{
		transfer_session_t *next = node->next;
		if (node->direct_fd >= 0)
		{
			close(node->direct_fd);
		}
		rt_free(node);
		node = next;
	}
	context->session_head = RT_NULL;

	if (context->session_lock)
	{
		rt_mutex_release(context->session_lock);
		rt_mutex_delete(context->session_lock);
		context->session_lock = RT_NULL;
	}
}

static transfer_session_t *session_clone(const transfer_session_t *seed)
{
	transfer_session_t *node = (transfer_session_t *)rt_malloc(sizeof(transfer_session_t));
	if (!node)
	{
		return RT_NULL;
	}
	memset(node, 0, sizeof(*node));
	if (seed)
	{
		memcpy(node, seed, sizeof(*node));
	}
	return node;
}

/**
 * @brief 新增传输会话，基于 seed 初始化并插入链表。
 */
transfer_session_t *server_context_add_session(server_context_t *context, const transfer_session_t *seed)
{
	if (!context)
	{
		return RT_NULL;
	}
	transfer_session_t *node = session_clone(seed);
	if (!node)
	{
		return RT_NULL;
	}

	if (node->direct_fd <= 0)
	{
		node->direct_fd = -1;
	}

	rt_mutex_take(context->session_lock, RT_WAITING_FOREVER);
	int count = 0;
	transfer_session_t *walker = context->session_head;
	while (walker)
	{
		count++;
		walker = walker->next;
	}
	if (count >= SERVER_MAX_TRANSFER_SESSIONS)
	{
		rt_mutex_release(context->session_lock);
		rt_free(node);
		return RT_NULL;
	}
	node->next = context->session_head;
	context->session_head = node;
	rt_mutex_release(context->session_lock);
	return node;
}

/**
 * @brief 按会话ID查找活跃的传输会话。
 */
transfer_session_t *server_context_find_session(server_context_t *context, const char *session_id)
{
	if (!context || !session_id)
	{
		return RT_NULL;
	}
	transfer_session_t *result = RT_NULL;
	rt_mutex_take(context->session_lock, RT_WAITING_FOREVER);
	transfer_session_t *node = context->session_head;
	while (node)
	{
		if (strncmp(node->session_id, session_id, sizeof(node->session_id)) == 0)
		{
			result = node;
			break;
		}
		node = node->next;
	}
	rt_mutex_release(context->session_lock);
	return result;
}

/**
 * @brief 移除指定会话并关闭文件描述符。
 */
void server_context_remove_session(server_context_t *context, const char *session_id)
{
	if (!context || !session_id)
	{
		return;
	}

	rt_mutex_take(context->session_lock, RT_WAITING_FOREVER);
	transfer_session_t *prev = RT_NULL;
	transfer_session_t *node = context->session_head;
	while (node)
	{
		if (strncmp(node->session_id, session_id, sizeof(node->session_id)) == 0)
		{
			if (prev)
			{
				prev->next = node->next;
			}
			else
			{
				context->session_head = node->next;
			}
			if (node->direct_fd >= 0)
			{
				close(node->direct_fd);
			}
			rt_free(node);
			break;
		}
		prev = node;
		node = node->next;
	}
	rt_mutex_release(context->session_lock);
}
