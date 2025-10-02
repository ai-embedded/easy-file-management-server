/**
 * @file unified_message.h
 * @brief 定义统一请求/响应的数据结构以及操作枚举。
 */

#ifndef UNIFIED_MESSAGE_H__
#define UNIFIED_MESSAGE_H__

#include <rtthread.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
	OP_UNKNOWN = 0,
	OP_PING = 1,
	OP_PONG = 2,
	OP_CONNECT = 3,
	OP_DISCONNECT = 4,
	OP_LIST_FILES = 16,
	OP_FILE_INFO = 17,
	OP_CREATE_DIR = 18,
	OP_DELETE_FILE = 19,
	OP_RENAME_FILE = 20,
	OP_UPLOAD_FILE = 32,
	OP_DOWNLOAD_FILE = 33,
	OP_UPLOAD_REQ = 48,
	OP_UPLOAD_DATA = 49,
	OP_UPLOAD_END = 50,
	OP_DOWNLOAD_REQ = 51,
	OP_DOWNLOAD_DATA = 52,
	OP_DOWNLOAD_END = 53
} operation_code_t;

typedef struct
{
	char action[16];
	char session_id[64];
	int32_t chunk_index;
	int32_t chunk_size;
	int32_t total_chunks;
	int32_t resume_flag;
} transfer_options_t;

typedef struct
{
	operation_code_t operation;
	char path[256];
	char name[128];
	char target[256];
	char client_id[64];
	char version[32];
	int32_t chunk_index;
	int32_t chunk_size;
	int32_t total_chunks;
	int64_t file_size;
	int64_t offset;
	int64_t timestamp;
	transfer_options_t options;
	uint8_t *data;
	rt_size_t data_length;
} unified_request_t;

typedef struct
{
	char name[128];
	char path[256];
	char type[16];
	int64_t size;
	char last_modified[32];
	char permissions[8];
	int is_readonly;
	char mime_type[64];
} file_info_t;

typedef struct
{
	char name[32];
	char version[16];
	char protocol[32];
	char root_dir[256];
	int64_t max_file_size;
	int32_t chunk_size;
	int32_t concurrent_ops;
} server_info_t;

typedef struct
{
	int success;
	char message[128];
	server_info_t server_info;
	file_info_t *files;
	int file_count;
	uint8_t *data;
	rt_size_t data_length;
	char session_id[64];
	int32_t chunk_index;
	int32_t total_chunks;
	int32_t accepted_chunk_size;
	int32_t progress_percent;
	int64_t file_size;
	int supports_resume;
	int done_flag;
	char status[32];
	int is_chunk;
} unified_response_t;

/** 创建/销毁接口 */
unified_request_t *unified_request_create(void);
void unified_request_destroy(unified_request_t *request);
unified_response_t *unified_response_create(void);
void unified_response_destroy(unified_response_t *response);

#ifdef __cplusplus
}
#endif

#endif /* UNIFIED_MESSAGE_H__ */

