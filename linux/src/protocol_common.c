#include "protocol_common.h"

#include "logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t CRC8_TABLE[256] = {
	0x00,0x07,0x0E,0x09,0x1C,0x1B,0x12,0x15,0x38,0x3F,0x36,0x31,0x24,0x23,0x2A,0x2D,
	0x70,0x77,0x7E,0x79,0x6C,0x6B,0x62,0x65,0x48,0x4F,0x46,0x41,0x54,0x53,0x5A,0x5D,
	0xE0,0xE7,0xEE,0xE9,0xFC,0xFB,0xF2,0xF5,0xD8,0xDF,0xD6,0xD1,0xC4,0xC3,0xCA,0xCD,
	0x90,0x97,0x9E,0x99,0x8C,0x8B,0x82,0x85,0xA8,0xAF,0xA6,0xA1,0xB4,0xB3,0xBA,0xBD,
	0xC7,0xC0,0xC9,0xCE,0xDB,0xDC,0xD5,0xD2,0xFF,0xF8,0xF1,0xF6,0xE3,0xE4,0xED,0xEA,
	0xB7,0xB0,0xB9,0xBE,0xAB,0xAC,0xA5,0xA2,0x8F,0x88,0x81,0x86,0x93,0x94,0x9D,0x9A,
	0x27,0x20,0x29,0x2E,0x3B,0x3C,0x35,0x32,0x1F,0x18,0x11,0x16,0x03,0x04,0x0D,0x0A,
	0x57,0x50,0x59,0x5E,0x4B,0x4C,0x45,0x42,0x6F,0x68,0x61,0x66,0x73,0x74,0x7D,0x7A,
	0x89,0x8E,0x87,0x80,0x95,0x92,0x9B,0x9C,0xB1,0xB6,0xBF,0xB8,0xAD,0xAA,0xA3,0xA4,
	0xF9,0xFE,0xF7,0xF0,0xE5,0xE2,0xEB,0xEC,0xC1,0xC6,0xCF,0xC8,0xDD,0xDA,0xD3,0xD4,
	0x69,0x6E,0x67,0x60,0x75,0x72,0x7B,0x7C,0x51,0x56,0x5F,0x58,0x4D,0x4A,0x43,0x44,
	0x19,0x1E,0x17,0x10,0x05,0x02,0x0B,0x0C,0x21,0x26,0x2F,0x28,0x3D,0x3A,0x33,0x34,
	0x4E,0x49,0x40,0x47,0x52,0x55,0x5C,0x5B,0x76,0x71,0x78,0x7F,0x6A,0x6D,0x64,0x63,
	0x3E,0x39,0x30,0x37,0x22,0x25,0x2C,0x2B,0x06,0x01,0x08,0x0F,0x1A,0x1D,0x14,0x13,
	0xAE,0xA9,0xA0,0xA7,0xB2,0xB5,0xBC,0xBB,0x96,0x91,0x98,0x9F,0x8A,0x8D,0x84,0x83,
	0xDE,0xD9,0xD0,0xD7,0xC2,0xC5,0xCC,0xCB,0xE6,0xE1,0xE8,0xEF,0xFA,0xFD,0xF4,0xF3
};

static uint64_t decode_varint_internal(const uint8_t *data, size_t length, size_t *offset, int *error)
{
	uint64_t result = 0;
	int shift = 0;
	while (*offset < length)
	{
		uint8_t byte = data[(*offset)++];
		result |= (uint64_t)(byte & 0x7F) << shift;
		if ((byte & 0x80) == 0)
		{
			if (error)
				*error = 0;
			return result;
		}
		shift += 7;
		if (shift > 63)
			break;
	}
	if (error)
		*error = -1;
	return 0;
}

static int decode_varint64(const uint8_t *data, size_t length, size_t *offset, uint64_t *value)
{
	int error = 0;
	uint64_t result = decode_varint_internal(data, length, offset, &error);
	if (error != 0)
		return -1;
	*value = result;
	return 0;
}

static int decode_length_delimited(const uint8_t *data, size_t length, size_t *offset, const uint8_t **out, size_t *out_length)
{
	uint64_t size = 0;
	if (decode_varint64(data, length, offset, &size) != 0)
		return -1;
	if (*offset + size > length)
		return -1;
	*out = data + *offset;
	*out_length = (size_t)size;
	*offset += (size_t)size;
	return 0;
}

void unified_request_init(UnifiedRequest *request)
{
	if (!request)
		return;
	memset(request, 0, sizeof(*request));
	request->chunk_index = -1;
	request->chunk_size = -1;
}

void unified_request_clear(UnifiedRequest *request)
{
	if (!request)
		return;
	free(request->data);
	request->data = NULL;
	request->data_length = 0;
}

static void copy_string(char *destination, size_t capacity, const uint8_t *data, size_t length)
{
	if (!destination || capacity == 0)
		return;
	size_t copy_len = length;
	if (copy_len >= capacity)
		copy_len = capacity - 1;
	memcpy(destination, data, copy_len);
	destination[copy_len] = '\0';
}

static void handle_operation_value(UnifiedRequest *request, uint64_t operation)
{
	switch (operation)
	{
	case CMD_PING:
		strncpy(request->operation, "PING", sizeof(request->operation) - 1);
		break;
	case CMD_PONG:
		strncpy(request->operation, "PONG", sizeof(request->operation) - 1);
		break;
	case CMD_CONNECT:
		strncpy(request->operation, "CONNECT", sizeof(request->operation) - 1);
		break;
	case CMD_DISCONNECT:
		strncpy(request->operation, "DISCONNECT", sizeof(request->operation) - 1);
		break;
	case CMD_LIST_FILES:
		strncpy(request->operation, "LIST_FILES", sizeof(request->operation) - 1);
		break;
	case CMD_FILE_INFO:
		strncpy(request->operation, "FILE_INFO", sizeof(request->operation) - 1);
		break;
	case CMD_CREATE_DIR:
		strncpy(request->operation, "CREATE_DIR", sizeof(request->operation) - 1);
		break;
	case CMD_DELETE_FILE:
		strncpy(request->operation, "DELETE_FILE", sizeof(request->operation) - 1);
		break;
	case CMD_RENAME_FILE:
		strncpy(request->operation, "RENAME_FILE", sizeof(request->operation) - 1);
		break;
	case CMD_UPLOAD_FILE:
		strncpy(request->operation, "UPLOAD_FILE", sizeof(request->operation) - 1);
		break;
	case CMD_DOWNLOAD_FILE:
		strncpy(request->operation, "DOWNLOAD_FILE", sizeof(request->operation) - 1);
		break;
	case CMD_UPLOAD_REQ:
		strncpy(request->operation, "UPLOAD_REQ", sizeof(request->operation) - 1);
		break;
	case CMD_UPLOAD_DATA:
		strncpy(request->operation, "UPLOAD_DATA", sizeof(request->operation) - 1);
		break;
	case CMD_UPLOAD_END:
		strncpy(request->operation, "UPLOAD_END", sizeof(request->operation) - 1);
		break;
	case CMD_DOWNLOAD_REQ:
		strncpy(request->operation, "DOWNLOAD_REQ", sizeof(request->operation) - 1);
		break;
	case CMD_DOWNLOAD_DATA:
		strncpy(request->operation, "DOWNLOAD_DATA", sizeof(request->operation) - 1);
		break;
	case CMD_DOWNLOAD_END:
		strncpy(request->operation, "DOWNLOAD_END", sizeof(request->operation) - 1);
		break;
	default:
		break;
	}
}

static void decode_options_entry(UnifiedRequest *request, const uint8_t *data, size_t length)
{
	size_t offset = 0;
	char key[64] = {0};
	char value[256] = {0};
	while (offset < length)
	{
		uint64_t tag = 0;
		if (decode_varint64(data, length, &offset, &tag) != 0)
			break;
		uint32_t field_number = (uint32_t)(tag >> 3);
		uint32_t wire_type = tag & 0x07;
		if (field_number == 1 && wire_type == 2)
		{
			const uint8_t *value_data = NULL;
			size_t value_len = 0;
			if (decode_length_delimited(data, length, &offset, &value_data, &value_len) != 0)
				break;
			copy_string(key, sizeof(key), value_data, value_len);
		}
		else if (field_number == 2 && wire_type == 2)
		{
			const uint8_t *value_data = NULL;
			size_t value_len = 0;
			if (decode_length_delimited(data, length, &offset, &value_data, &value_len) != 0)
				break;
			copy_string(value, sizeof(value), value_data, value_len);
		}
		else
		{
			if (wire_type == 0)
			{
				uint64_t dummy;
				decode_varint64(data, length, &offset, &dummy);
			}
			else if (wire_type == 2)
			{
				const uint8_t *dummy_data = NULL;
				size_t dummy_len = 0;
				decode_length_delimited(data, length, &offset, &dummy_data, &dummy_len);
			}
			else if (wire_type == 5)
			{
				offset += 4;
			}
			else if (wire_type == 1)
			{
				offset += 8;
			}
		}
	}
	if (key[0])
	{
		if (strcmp(key, "sessionId") == 0)
		{
			strncpy(request->options_session_id, value, sizeof(request->options_session_id) - 1);
		}
		else if (strcmp(key, "action") == 0)
		{
			strncpy(request->options_action, value, sizeof(request->options_action) - 1);
		}
		else if (strcmp(key, "newPath") == 0 || strcmp(key, "targetPath") == 0 || strcmp(key, "destinationPath") == 0)
		{
			strncpy(request->options_new_path, value, sizeof(request->options_new_path) - 1);
		}
		else if (strcmp(key, "chunkIndex") == 0)
		{
			request->chunk_index = (int32_t)atoi(value);
		}
		else if (strcmp(key, "chunkSize") == 0)
		{
			request->chunk_size = (int32_t)atoi(value);
		}
	}
}

int decode_unified_request(const uint8_t *data, size_t length, UnifiedRequest *request)
{
	if (!data || !request)
		return -1;
	unified_request_init(request);
	size_t offset = 0;
	while (offset < length)
	{
		uint64_t tag = 0;
		if (decode_varint64(data, length, &offset, &tag) != 0)
			break;
		uint32_t field_number = (uint32_t)(tag >> 3);
		uint32_t wire_type = (uint32_t)(tag & 0x07);
		if (wire_type == 2)
		{
			const uint8_t *value_data = NULL;
			size_t value_length = 0;
			if (decode_length_delimited(data, length, &offset, &value_data, &value_length) != 0)
				break;
			switch (field_number)
			{
			case 2:
				copy_string(request->path, sizeof(request->path), value_data, value_length);
				break;
			case 3:
				copy_string(request->name, sizeof(request->name), value_data, value_length);
				break;
			case 4:
				request->data = (uint8_t *)malloc(value_length);
				if (!request->data)
					return -1;
				memcpy(request->data, value_data, value_length);
				request->data_length = value_length;
				request->has_data = 1;
				break;
			case 5:
				copy_string(request->new_name, sizeof(request->new_name), value_data, value_length);
				break;
			case 6:
				decode_options_entry(request, value_data, value_length);
				break;
			case 10:
				/* chunk hash 未使用 */
				break;
			case 11:
				copy_string(request->client_id, sizeof(request->client_id), value_data, value_length);
				break;
			case 12:
				copy_string(request->version, sizeof(request->version), value_data, value_length);
				break;
			case 14:
				copy_string(request->name, sizeof(request->name), value_data, value_length);
				break;
			case 16:
				/* checksum 忽略 */
				break;
			case 18:
				/* preferred format 忽略 */
				break;
			default:
				break;
			}
		}
		else if (wire_type == 0)
		{
			uint64_t value = 0;
			if (decode_varint64(data, length, &offset, &value) != 0)
				break;
			switch (field_number)
			{
			case 1:
				handle_operation_value(request, value);
				break;
			case 7:
				request->is_chunk = value ? 1 : 0;
				break;
			case 8:
				request->chunk_index = (int32_t)value;
				break;
			case 9:
				request->total_chunks = (int32_t)value;
				break;
			case 13:
				/* supported formats 重复字段，忽略 */
				break;
			case 15:
				request->file_size = (int64_t)value;
				break;
			case 17:
				request->chunk_size = (int32_t)value;
				break;
			default:
				break;
			}
		}
		else
		{
			if (wire_type == 5)
				offset += 4;
			else if (wire_type == 1)
				offset += 8;
		}
	}
	if (request->options_session_id[0])
		strncpy(request->session_id, request->options_session_id, sizeof(request->session_id) - 1);
	return 0;
}

void byte_buffer_init(ByteBuffer *buffer, size_t initial_capacity)
{
	if (!buffer)
		return;
	buffer->length = 0;
	buffer->capacity = initial_capacity > 0 ? initial_capacity : 128;
	buffer->data = (uint8_t *)malloc(buffer->capacity);
	if (!buffer->data)
	{
		buffer->capacity = 0;
	}
}

void byte_buffer_free(ByteBuffer *buffer)
{
	if (!buffer)
		return;
	free(buffer->data);
	buffer->data = NULL;
	buffer->length = 0;
	buffer->capacity = 0;
}

static int ensure_capacity(ByteBuffer *buffer, size_t additional)
{
	if (!buffer || additional == 0)
		return 0;
	if (buffer->length + additional <= buffer->capacity)
		return 0;
	size_t new_capacity = buffer->capacity ? buffer->capacity : 128;
	while (new_capacity < buffer->length + additional)
		new_capacity *= 2;
	uint8_t *resized = (uint8_t *)realloc(buffer->data, new_capacity);
	if (!resized)
		return -1;
	buffer->data = resized;
	buffer->capacity = new_capacity;
	return 0;
}

int byte_buffer_append(ByteBuffer *buffer, const uint8_t *data, size_t length)
{
	if (!buffer || !data)
		return -1;
	if (ensure_capacity(buffer, length) != 0)
		return -1;
	memcpy(buffer->data + buffer->length, data, length);
	buffer->length += length;
	return 0;
}

int byte_buffer_append_byte(ByteBuffer *buffer, uint8_t value)
{
	if (!buffer)
		return -1;
	if (ensure_capacity(buffer, 1) != 0)
		return -1;
	buffer->data[buffer->length++] = value;
	return 0;
}

static int encode_key(ByteBuffer *buffer, int field_number, int wire_type)
{
	uint32_t key = (uint32_t)((field_number << 3) | wire_type);
	return encode_varint(buffer, key);
}

int encode_varint(ByteBuffer *buffer, uint64_t value)
{
	if (!buffer)
		return -1;
	while (value > 0x7F)
	{
		uint8_t byte = (uint8_t)((value & 0x7F) | 0x80);
		if (byte_buffer_append_byte(buffer, byte) != 0)
			return -1;
		value >>= 7;
	}
	return byte_buffer_append_byte(buffer, (uint8_t)value);
}

int encode_bool(ByteBuffer *buffer, int field_number, int value)
{
	if (encode_key(buffer, field_number, 0) != 0)
		return -1;
	return encode_varint(buffer, value ? 1 : 0);
}

int encode_int(ByteBuffer *buffer, int field_number, int64_t value)
{
	if (encode_key(buffer, field_number, 0) != 0)
		return -1;
	return encode_varint(buffer, (uint64_t)value);
}

int encode_string(ByteBuffer *buffer, int field_number, const char *value)
{
	if (!value)
		return 0;
	size_t length = strlen(value);
	if (encode_key(buffer, field_number, 2) != 0)
		return -1;
	if (encode_varint(buffer, length) != 0)
		return -1;
	return byte_buffer_append(buffer, (const uint8_t *)value, length);
}

int encode_bytes(ByteBuffer *buffer, int field_number, const uint8_t *data, size_t length)
{
	if (!data)
		return 0;
	if (encode_key(buffer, field_number, 2) != 0)
		return -1;
	if (encode_varint(buffer, length) != 0)
		return -1;
	return byte_buffer_append(buffer, data, length);
}

int encode_message(ByteBuffer *buffer, int field_number, const uint8_t *data, size_t length)
{
	if (!data)
		return 0;
	if (encode_key(buffer, field_number, 2) != 0)
		return -1;
	if (encode_varint(buffer, length) != 0)
		return -1;
	return byte_buffer_append(buffer, data, length);
}

int encode_server_info(ByteBuffer *buffer,
	const char *name,
	const char *version,
	const char *protocol,
	const char *root_dir,
	int64_t max_file_size,
	int64_t chunk_size,
	int32_t concurrent_operations)
{
	ByteBuffer nested;
	byte_buffer_init(&nested, 128);
	if (!nested.data)
		return -1;
	if (name)
		encode_string(&nested, 1, name);
	if (version)
		encode_string(&nested, 2, version);
	if (protocol)
		encode_string(&nested, 3, protocol);
	encode_string(&nested, 4, "protobuf");
	if (root_dir)
		encode_string(&nested, 5, root_dir);
	if (max_file_size >= 0)
		encode_int(&nested, 6, max_file_size);
	if (chunk_size >= 0)
		encode_int(&nested, 7, chunk_size);
	if (concurrent_operations >= 0)
		encode_int(&nested, 8, concurrent_operations);
	int result = encode_message(buffer, 15, nested.data, nested.length);
	byte_buffer_free(&nested);
	return result;
}

int encode_file_info(ByteBuffer *buffer, int field_number, const FileInfo *info)
{
	if (!info)
		return 0;
	ByteBuffer nested;
	byte_buffer_init(&nested, 128);
	if (!nested.data)
		return -1;
	encode_string(&nested, 1, info->name);
	encode_string(&nested, 2, info->path);
	if (info->type == FILE_ENTRY_DIRECTORY)
		encode_string(&nested, 3, "directory");
	else
		encode_string(&nested, 3, "file");
	encode_int(&nested, 4, (int64_t)info->size);
	encode_string(&nested, 5, info->last_modified);
	encode_string(&nested, 6, info->permissions);
	encode_bool(&nested, 7, info->is_readonly);
	encode_string(&nested, 8, info->mime_type);
	int result = encode_message(buffer, field_number, nested.data, nested.length);
	byte_buffer_free(&nested);
	return result;
}

uint8_t crc8_update(uint8_t current, const uint8_t *data, size_t length)
{
	uint8_t crc = current;
	for (size_t i = 0; i < length; ++i)
	{
		crc = CRC8_TABLE[crc ^ data[i]];
	}
	return crc;
}

uint8_t crc8_compute(const uint8_t *data, size_t length)
{
	return crc8_update(0, data, length);
}
