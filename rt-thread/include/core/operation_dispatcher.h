/**
 * @file operation_dispatcher.h
 * @brief 定义操作调度接口，负责根据请求指令执行对应的业务逻辑。
 */

#ifndef OPERATION_DISPATCHER_H__
#define OPERATION_DISPATCHER_H__

#include "core/server_context.h"
#include "protocol/unified_message.h"

rt_err_t dispatcher_handle_request(server_context_t *context,
				const unified_request_t *request,
				unified_response_t *response);

#endif /* OPERATION_DISPATCHER_H__ */

