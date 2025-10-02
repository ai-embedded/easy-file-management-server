/**
 * @file tcp_server.h
 * @brief TCP 传输层，负责监听、接受连接并驱动协议解析。
 */

#ifndef TCP_SERVER_H__
#define TCP_SERVER_H__

#include "core/server_context.h"

rt_err_t tcp_server_start(server_context_t *context);

#endif /* TCP_SERVER_H__ */

