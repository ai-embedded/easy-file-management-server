/**
 * @file file_service.h
 * @brief 文件系统适配层，封装 RT-Thread DFS 的常用操作。
 */

#ifndef FILE_SERVICE_H__
#define FILE_SERVICE_H__

#include "protocol/unified_message.h"
#include "core/server_context.h"

rt_err_t file_service_ensure_root(server_context_t *context);
rt_err_t file_service_list(const server_context_t *context, const char *path,
				file_info_t **out_list, int *out_count, char *message, rt_size_t message_size);
rt_err_t file_service_info(const server_context_t *context, const char *path,
				file_info_t *info, char *message, rt_size_t message_size);
rt_err_t file_service_delete(const server_context_t *context, const char *path,
				char *message, rt_size_t message_size);
rt_err_t file_service_rename(const server_context_t *context, const char *old_path,
				const char *new_path, char *message, rt_size_t message_size);
rt_err_t file_service_create_dir(const server_context_t *context, const char *parent,
				const char *name, char *message, rt_size_t message_size);
rt_err_t file_service_read_chunk(const server_context_t *context, const char *path,
				int32_t chunk_size, int32_t chunk_index, uint8_t **out_data,
				rt_size_t *out_length, int64_t *out_file_size, int32_t *out_total_chunks,
				char *message, rt_size_t message_size);
rt_err_t file_service_prepare_upload(server_context_t *context, transfer_session_t *session,
				char *message, rt_size_t message_size);
rt_err_t file_service_write_chunk(transfer_session_t *session, int32_t chunk_index,
				const uint8_t *data, rt_size_t length, char *message, rt_size_t message_size);

#endif /* FILE_SERVICE_H__ */

