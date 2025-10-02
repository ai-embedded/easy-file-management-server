/**
 * @file server_config.h
 * @brief TCP 文件服务端的全局宏配置。
 *
 * 使用宏便于在资源受限的平台上快速调整端口、缓冲区以及会话数量等参数，
 * 同时也为未来扩展 HTTP/FTP 服务端提供统一的配置入口。
 */

#ifndef SERVER_CONFIG_H__
#define SERVER_CONFIG_H__

#include <rtconfig.h>

/* ======================== 网络参数 ======================== */

/** 默认监听端口，可通过编译时 -DSERVER_DEFAULT_PORT=xxxx 覆盖 */
#ifndef SERVER_DEFAULT_PORT
#define SERVER_DEFAULT_PORT		(8765)
#endif

/** 最大连接等待队列 */
#ifndef SERVER_LISTEN_BACKLOG
#define SERVER_LISTEN_BACKLOG		(5)
#endif

/** 单个连接的接收缓冲区大小 */
#ifndef SERVER_RECV_BUFFER_SIZE
#define SERVER_RECV_BUFFER_SIZE	(64 * 1024)
#endif

/** 发送缓冲区，主要用于帧拼装 */
#ifndef SERVER_SEND_BUFFER_SIZE
#define SERVER_SEND_BUFFER_SIZE	(64 * 1024)
#endif

/* ======================== 文件系统参数 ======================== */

/** 根目录路径，可在移植时切换到 SD 卡、SPI Flash 等位置 */
#ifndef SERVER_ROOT_PATH
#define SERVER_ROOT_PATH		"/tcp_test_root"
#endif

/** 单次枚举目录的最大条目数，确保在内存紧张时行为可控 */
#ifndef SERVER_MAX_LIST_FILES
#define SERVER_MAX_LIST_FILES	(128)
#endif

/**
 * 上传分块默认大小，客户端可在协议层请求修改，但仍会做边界裁剪。
 * 该值需要兼顾内存占用与吞吐表现。
 */
#ifndef SERVER_DEFAULT_CHUNK_SIZE
#define SERVER_DEFAULT_CHUNK_SIZE	(64 * 1024)
#endif

/** 上传/下载允许的最大块大小 */
#ifndef SERVER_MAX_CHUNK_SIZE
#define SERVER_MAX_CHUNK_SIZE	(4 * 1024 * 1024)
#endif

/** 上传/下载允许的最小块大小 */
#ifndef SERVER_MIN_CHUNK_SIZE
#define SERVER_MIN_CHUNK_SIZE	(8 * 1024)
#endif

/** 允许的最大会话数量（上传+下载总数） */
#ifndef SERVER_MAX_TRANSFER_SESSIONS
#define SERVER_MAX_TRANSFER_SESSIONS	(8)
#endif

/* ======================== 任务与线程参数 ======================== */

/** 主监听线程栈大小 */
#ifndef SERVER_THREAD_STACK_SIZE
#define SERVER_THREAD_STACK_SIZE	(8 * 1024)
#endif

/** 主线程优先级（数值越小优先级越高） */
#ifndef SERVER_THREAD_PRIORITY
#define SERVER_THREAD_PRIORITY	(20)
#endif

/** 连接工作线程的栈大小 */
#ifndef SERVER_WORKER_STACK_SIZE
#define SERVER_WORKER_STACK_SIZE	(12 * 1024)
#endif

/** 连接工作线程优先级 */
#ifndef SERVER_WORKER_PRIORITY
#define SERVER_WORKER_PRIORITY	(21)
#endif

/* ======================== 调试选项 ======================== */

/** 启用额外的协议解析日志 */
#ifndef SERVER_ENABLE_PROTOCOL_TRACE
#define SERVER_ENABLE_PROTOCOL_TRACE	(0)
#endif

/** 错误时是否断言中止，发布版可关闭 */
#ifndef SERVER_ABORT_ON_FATAL
#define SERVER_ABORT_ON_FATAL		(0)
#endif

#endif /* SERVER_CONFIG_H__ */

