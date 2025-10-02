#ifndef SESSION_MANAGER_H
#define SESSION_MANAGER_H

#include <stdint.h>
#include <stdio.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct UploadSession
{
	char session_id[128];
	char relative_path[512];
	char absolute_path[512];
	FILE *handle;
	int64_t file_size;
	int32_t chunk_size;
	int32_t total_chunks;
	int64_t bytes_received;
	int32_t received_count;
	unsigned char *received_bitmap;
	time_t start_time;
	time_t last_activity;
	struct UploadSession *next;
} UploadSession;

typedef struct DownloadSession
{
	char session_id[128];
	char relative_path[512];
	char absolute_path[512];
	FILE *handle;
	int64_t file_size;
	int32_t chunk_size;
	int32_t total_chunks;
	int32_t next_chunk;
	int64_t bytes_sent;
	unsigned char *served_bitmap;
	int32_t served_count;
	time_t start_time;
	time_t last_activity;
	struct DownloadSession *next;
} DownloadSession;

void session_manager_init(int session_timeout_seconds);
void session_manager_shutdown(void);
void session_manager_tick(void);

UploadSession *session_manager_create_upload(const char *session_id,
	const char *relative_path,
	const char *absolute_path,
	int64_t file_size,
	int32_t chunk_size,
	int32_t total_chunks);

UploadSession *session_manager_get_upload(const char *session_id);
void session_manager_update_upload_activity(UploadSession *session);
void session_manager_mark_upload_chunk(UploadSession *session, int32_t chunk_index, size_t bytes);
void session_manager_close_upload(UploadSession *session);
void session_manager_remove_upload(const char *session_id);

DownloadSession *session_manager_create_download(const char *relative_path,
	const char *absolute_path,
	int64_t file_size,
	int32_t chunk_size,
	int32_t total_chunks,
	const char *session_id_hint);

DownloadSession *session_manager_get_download(const char *session_id);
void session_manager_update_download_activity(DownloadSession *session);
void session_manager_mark_download_chunk(DownloadSession *session, int32_t chunk_index, size_t bytes);
void session_manager_remove_download(const char *session_id);

int session_manager_is_chunk_marked(const unsigned char *bitmap, int32_t chunk_index);

#ifdef __cplusplus
}
#endif

#endif /* SESSION_MANAGER_H */
