#ifndef PROTOCOL_COMMON_H
#define PROTOCOL_COMMON_H

#include "file_manager.h"

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FRAME_MAGIC 0xAA55
#define FRAME_TRAILER 0x55AA

typedef enum TcpCommand
{
	CMD_PING = 1,
	CMD_PONG = 2,
	CMD_CONNECT = 3,
	CMD_DISCONNECT = 4,
	CMD_LIST_FILES = 16,
	CMD_FILE_INFO = 17,
	CMD_CREATE_DIR = 18,
	CMD_DELETE_FILE = 19,
	CMD_RENAME_FILE = 20,
	CMD_UPLOAD_FILE = 32,
	CMD_DOWNLOAD_FILE = 33,
	CMD_UPLOAD_REQ = 48,
	CMD_UPLOAD_DATA = 49,
	CMD_UPLOAD_END = 50,
	CMD_DOWNLOAD_REQ = 51,
	CMD_DOWNLOAD_DATA = 52,
	CMD_DOWNLOAD_END = 53
} TcpCommand;

typedef struct UnifiedRequest
{
	char operation[32];
	char path[512];
	char name[256];
	char new_name[256];
	char new_path[512];
	char client_id[128];
	char version[32];
	char session_id[128];
	char options_session_id[128];
	char options_action[64];
	char options_new_path[512];
	int64_t file_size;
	int32_t chunk_size;
	int32_t chunk_index;
	int32_t total_chunks;
	int is_chunk;
	int has_data;
	uint8_t *data;
	size_t data_length;
} UnifiedRequest;

typedef struct ByteBuffer
{
	uint8_t *data;
	size_t length;
	size_t capacity;
} ByteBuffer;

void unified_request_init(UnifiedRequest *request);
void unified_request_clear(UnifiedRequest *request);
int decode_unified_request(const uint8_t *data, size_t length, UnifiedRequest *request);

void byte_buffer_init(ByteBuffer *buffer, size_t initial_capacity);
void byte_buffer_free(ByteBuffer *buffer);
int byte_buffer_append(ByteBuffer *buffer, const uint8_t *data, size_t length);
int byte_buffer_append_byte(ByteBuffer *buffer, uint8_t value);

int encode_varint(ByteBuffer *buffer, uint64_t value);
int encode_bool(ByteBuffer *buffer, int field_number, int value);
int encode_int(ByteBuffer *buffer, int field_number, int64_t value);
int encode_string(ByteBuffer *buffer, int field_number, const char *value);
int encode_bytes(ByteBuffer *buffer, int field_number, const uint8_t *data, size_t length);
int encode_message(ByteBuffer *buffer, int field_number, const uint8_t *data, size_t length);

int encode_server_info(ByteBuffer *buffer,
	const char *name,
	const char *version,
	const char *protocol,
	const char *root_dir,
	int64_t max_file_size,
	int64_t chunk_size,
	int32_t concurrent_operations);

int encode_file_info(ByteBuffer *buffer, int field_number, const FileInfo *info);

uint8_t crc8_compute(const uint8_t *data, size_t length);
uint8_t crc8_update(uint8_t current, const uint8_t *data, size_t length);

#ifdef __cplusplus
}
#endif

#endif /* PROTOCOL_COMMON_H */
