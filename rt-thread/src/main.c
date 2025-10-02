/**
 * @file main.c
 * @brief RT-Thread TCP 文件服务端入口。
 */

#include <rtthread.h>
#include <rtthread.h>
#define DBG_TAG "tcp.main"
#define DBG_LVL DBG_INFO
#include <rtdbg.h>
#include "common/server_config.h"
#include "core/server_context.h"
#include "storage/file_service.h"
#include "transports/tcp/tcp_server.h"

static server_context_t g_server_context;

static void server_entry(void *parameter)
{
	RT_UNUSED(parameter);
	if (server_context_init(&g_server_context) != RT_EOK)
	{
		LOG_E("server context init failed");
		return;
	}

	if (file_service_ensure_root(&g_server_context) != RT_EOK)
	{
		LOG_E("ensure root path failed");
		server_context_deinit(&g_server_context);
		return;
	}

	if (tcp_server_start(&g_server_context) != RT_EOK)
	{
		LOG_E("tcp server start failed");
	}

	server_context_deinit(&g_server_context);
}

int rt_application_init(void)
{
	rt_thread_t tid = rt_thread_create("tcp_srv",
		server_entry,
		RT_NULL,
		SERVER_THREAD_STACK_SIZE,
		SERVER_THREAD_PRIORITY,
		10);

	if (tid == RT_NULL)
	{
		return -RT_ERROR;
	}

	rt_thread_startup(tid);
	return RT_EOK;
}
