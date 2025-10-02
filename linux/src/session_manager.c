#include "session_manager.h"

#include "logger.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
static CRITICAL_SECTION g_session_lock;
#else
#include <pthread.h>
static pthread_mutex_t g_session_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

#define SESSION_TAG "SESSION"

static UploadSession *g_upload_head = NULL;
static DownloadSession *g_download_head = NULL;
static int g_timeout_seconds = 600;

#ifdef _WIN32
#define LOCK() EnterCriticalSection(&g_session_lock)
#define UNLOCK() LeaveCriticalSection(&g_session_lock)
#else
#define LOCK() pthread_mutex_lock(&g_session_lock)
#define UNLOCK() pthread_mutex_unlock(&g_session_lock)
#endif

static unsigned char *allocate_bitmap(int32_t total_chunks)
{
	if (total_chunks <= 0)
		return NULL;
	size_t bytes = (size_t)((total_chunks + 7) / 8);
	return (unsigned char *)calloc(bytes, sizeof(unsigned char));
}

static void free_bitmap(unsigned char *bitmap)
{
	free(bitmap);
}

static void close_session_file(FILE **handle)
{
	if (handle && *handle)
	{
		fclose(*handle);
		*handle = NULL;
	}
}

void session_manager_init(int session_timeout_seconds)
{
#ifdef _WIN32
	InitializeCriticalSection(&g_session_lock);
#endif
	g_upload_head = NULL;
	g_download_head = NULL;
	g_timeout_seconds = session_timeout_seconds > 0 ? session_timeout_seconds : 600;
}

static void free_upload_session(UploadSession *session)
{
	if (!session)
		return;
	close_session_file(&session->handle);
	free_bitmap(session->received_bitmap);
	free(session);
}

static void free_download_session(DownloadSession *session)
{
	if (!session)
		return;
	close_session_file(&session->handle);
	free_bitmap(session->served_bitmap);
	free(session);
}

void session_manager_shutdown(void)
{
	LOCK();
	UploadSession *u = g_upload_head;
	while (u)
	{
		UploadSession *next = u->next;
		free_upload_session(u);
		u = next;
	}
	g_upload_head = NULL;
	DownloadSession *d = g_download_head;
	while (d)
	{
		DownloadSession *next = d->next;
		free_download_session(d);
		d = next;
	}
	g_download_head = NULL;
	UNLOCK();
#ifdef _WIN32
	DeleteCriticalSection(&g_session_lock);
#endif
}

static void remove_upload_locked(const char *session_id)
{
	UploadSession *prev = NULL;
	UploadSession *curr = g_upload_head;
	while (curr)
	{
		if (strcmp(curr->session_id, session_id) == 0)
		{
			if (prev)
				prev->next = curr->next;
			else
				g_upload_head = curr->next;
			free_upload_session(curr);
			return;
		}
		prev = curr;
		curr = curr->next;
	}
}

static void remove_download_locked(const char *session_id)
{
	DownloadSession *prev = NULL;
	DownloadSession *curr = g_download_head;
	while (curr)
	{
		if (strcmp(curr->session_id, session_id) == 0)
		{
			if (prev)
				prev->next = curr->next;
			else
				g_download_head = curr->next;
			free_download_session(curr);
			return;
		}
		prev = curr;
		curr = curr->next;
	}
}

UploadSession *session_manager_create_upload(const char *session_id,
	const char *relative_path,
	const char *absolute_path,
	int64_t file_size,
	int32_t chunk_size,
	int32_t total_chunks)
{
	if (!session_id)
		return NULL;
	UploadSession *session = (UploadSession *)calloc(1, sizeof(UploadSession));
	if (!session)
		return NULL;
	strncpy(session->session_id, session_id, sizeof(session->session_id) - 1);
	strncpy(session->relative_path, relative_path ? relative_path : "", sizeof(session->relative_path) - 1);
	strncpy(session->absolute_path, absolute_path ? absolute_path : "", sizeof(session->absolute_path) - 1);
	session->file_size = file_size;
	session->chunk_size = chunk_size;
	session->total_chunks = total_chunks;
	session->start_time = time(NULL);
	session->last_activity = session->start_time;
	session->received_bitmap = allocate_bitmap(total_chunks);
	if (total_chunks > 0 && !session->received_bitmap)
	{
		free(session);
		return NULL;
	}
	LOCK();
	remove_upload_locked(session_id);
	session->next = g_upload_head;
	g_upload_head = session;
	UNLOCK();
	LOG_INFO(SESSION_TAG, "创建上传会话 %s (path=%s, size=%" PRIi64 ", chunks=%d)", session->session_id, session->relative_path, session->file_size, session->total_chunks);
	return session;
}

UploadSession *session_manager_get_upload(const char *session_id)
{
	if (!session_id)
		return NULL;
	LOCK();
	UploadSession *curr = g_upload_head;
	while (curr)
	{
		if (strcmp(curr->session_id, session_id) == 0)
		{
			UNLOCK();
			return curr;
		}
		curr = curr->next;
	}
	UNLOCK();
	return NULL;
}

void session_manager_update_upload_activity(UploadSession *session)
{
	if (!session)
		return;
	session->last_activity = time(NULL);
}

static void set_bitmap_bit(unsigned char *bitmap, int32_t index)
{
	if (!bitmap || index < 0)
		return;
	size_t byte_index = (size_t)index / 8;
	unsigned char mask = (unsigned char)(1u << (index % 8));
	bitmap[byte_index] |= mask;
}

int session_manager_is_chunk_marked(const unsigned char *bitmap, int32_t index)
{
	if (!bitmap || index < 0)
		return 0;
	size_t byte_index = (size_t)index / 8;
	unsigned char mask = (unsigned char)(1u << (index % 8));
	return (bitmap[byte_index] & mask) != 0;
}

void session_manager_mark_upload_chunk(UploadSession *session, int32_t chunk_index, size_t bytes)
{
	if (!session || chunk_index < 0)
		return;
	if (session->received_bitmap)
	{
		if (!session_manager_is_chunk_marked(session->received_bitmap, chunk_index))
		{
			session->received_count++;
			session->bytes_received += (int64_t)bytes;
		}
		set_bitmap_bit(session->received_bitmap, chunk_index);
	}
	else
	{
		session->bytes_received += (int64_t)bytes;
	}
	session->last_activity = time(NULL);
}

void session_manager_close_upload(UploadSession *session)
{
	if (!session)
		return;
	close_session_file(&session->handle);
}

void session_manager_remove_upload(const char *session_id)
{
	if (!session_id)
		return;
	LOCK();
	remove_upload_locked(session_id);
	UNLOCK();
}

static void ensure_session_id(char *buffer, size_t capacity, const char *hint)
{
	if (hint && *hint)
	{
		strncpy(buffer, hint, capacity - 1);
		buffer[capacity - 1] = '\0';
		return;
	}
	time_t now = time(NULL);
	unsigned long rand_value = (unsigned long)rand();
	snprintf(buffer, capacity, "dl_%ld_%lu", (long)now, rand_value);
}

DownloadSession *session_manager_create_download(const char *relative_path,
	const char *absolute_path,
	int64_t file_size,
	int32_t chunk_size,
	int32_t total_chunks,
	const char *session_id_hint)
{
	DownloadSession *session = (DownloadSession *)calloc(1, sizeof(DownloadSession));
	if (!session)
		return NULL;
	ensure_session_id(session->session_id, sizeof(session->session_id), session_id_hint);
	strncpy(session->relative_path, relative_path ? relative_path : "", sizeof(session->relative_path) - 1);
	strncpy(session->absolute_path, absolute_path ? absolute_path : "", sizeof(session->absolute_path) - 1);
	session->file_size = file_size;
	session->chunk_size = chunk_size;
	session->total_chunks = total_chunks;
	session->start_time = time(NULL);
	session->last_activity = session->start_time;
	session->served_bitmap = allocate_bitmap(total_chunks);
	if (total_chunks > 0 && !session->served_bitmap)
	{
		free(session);
		return NULL;
	}
	LOCK();
	remove_download_locked(session->session_id);
	session->next = g_download_head;
	g_download_head = session;
	UNLOCK();
	LOG_INFO(SESSION_TAG, "创建下载会话 %s (path=%s, size=%" PRIi64 ", chunks=%d)", session->session_id, session->relative_path, session->file_size, session->total_chunks);
	return session;
}

DownloadSession *session_manager_get_download(const char *session_id)
{
	if (!session_id)
		return NULL;
	LOCK();
	DownloadSession *curr = g_download_head;
	while (curr)
	{
		if (strcmp(curr->session_id, session_id) == 0)
		{
			UNLOCK();
			return curr;
		}
		curr = curr->next;
	}
	UNLOCK();
	return NULL;
}

void session_manager_update_download_activity(DownloadSession *session)
{
	if (!session)
		return;
	session->last_activity = time(NULL);
}

void session_manager_mark_download_chunk(DownloadSession *session, int32_t chunk_index, size_t bytes)
{
	if (!session || chunk_index < 0)
		return;
	if (session->served_bitmap)
	{
		if (!session_manager_is_chunk_marked(session->served_bitmap, chunk_index))
		{
			session->served_count++;
			session->bytes_sent += (int64_t)bytes;
		}
		set_bitmap_bit(session->served_bitmap, chunk_index);
	}
	else
	{
		session->bytes_sent += (int64_t)bytes;
	}
	session->next_chunk = chunk_index + 1;
	session->last_activity = time(NULL);
}

void session_manager_remove_download(const char *session_id)
{
	if (!session_id)
		return;
	LOCK();
	remove_download_locked(session_id);
	UNLOCK();
}

void session_manager_tick(void)
{
	time_t now = time(NULL);
	LOCK();
	UploadSession *prev_u = NULL;
	UploadSession *curr_u = g_upload_head;
	while (curr_u)
	{
		if ((int)(now - curr_u->last_activity) > g_timeout_seconds)
		{
			LOG_WARN(SESSION_TAG, "上传会话超时清理: %s", curr_u->session_id);
			UploadSession *to_free = curr_u;
			if (prev_u)
				prev_u->next = curr_u->next;
			else
				g_upload_head = curr_u->next;
			free_upload_session(to_free);
			curr_u = (prev_u) ? prev_u->next : g_upload_head;
			continue;
		}
		prev_u = curr_u;
		curr_u = curr_u->next;
	}

	DownloadSession *prev_d = NULL;
	DownloadSession *curr_d = g_download_head;
	while (curr_d)
	{
		if ((int)(now - curr_d->last_activity) > g_timeout_seconds)
		{
			LOG_WARN(SESSION_TAG, "下载会话超时清理: %s", curr_d->session_id);
			DownloadSession *to_free = curr_d;
			if (prev_d)
				prev_d->next = curr_d->next;
			else
				g_download_head = curr_d->next;
			free_download_session(to_free);
			curr_d = (prev_d) ? prev_d->next : g_download_head;
			continue;
		}
		prev_d = curr_d;
		curr_d = curr_d->next;
	}
	UNLOCK();
}
