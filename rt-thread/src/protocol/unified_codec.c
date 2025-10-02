#include <rtthread.h>
#include <rtdbg.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "protocol/unified_codec.h"

typedef struct
{
	uint8_t *data;
	rt_size_t length;
	rt_size_t capacity;
} pb_buffer_t;

static rt_err_t pb_buffer_reserve(pb_buffer_t *buf, rt_size_t extra)
{
	if (buf->length + extra <= buf->capacity)
	{
		return RT_EOK;
	}
	rt_size_t new_cap = buf->capacity ? buf->capacity : 256;
	while (new_cap < buf->length + extra)
	{
		new_cap *= 2;
	}
	uint8_t *new_data = (uint8_t *)rt_realloc(buf->data, new_cap);
	if (!new_data)
	{
		return -RT_ENOMEM;
	}
	buf->data = new_data;
	buf->capacity = new_cap;
	return RT_EOK;
}

static rt_err_t pb_buffer_append(pb_buffer_t *buf, const uint8_t *data, rt_size_t len)
{
	RT_ASSERT(buf);
	if (pb_buffer_reserve(buf, len) != RT_EOK)
	{
		return -RT_ENOMEM;
	}
	memcpy(buf->data + buf->length, data, len);
	buf->length += len;
	return RT_EOK;
}

static rt_err_t pb_buffer_append_byte(pb_buffer_t *buf, uint8_t value)
{
	return pb_buffer_append(buf, &value, 1);
}

static rt_err_t pb_encode_varint(pb_buffer_t *buf, uint64_t value)
{
	uint8_t tmp[10];
	int idx = 0;
	while (1)
	{
		uint8_t byte = (uint8_t)(value & 0x7F);
		value >>= 7;
		if (value)
		{
			tmp[idx++] = (uint8_t)(byte | 0x80);
		}
		else
		{
			tmp[idx++] = byte;
			break;
		}
	}
	return pb_buffer_append(buf, tmp, idx);
}

static rt_err_t pb_encode_key(pb_buffer_t *buf, uint32_t field_number, uint8_t wire_type)
{
	return pb_encode_varint(buf, ((uint64_t)field_number << 3) | wire_type);
}

static rt_err_t pb_encode_length_delimited(pb_buffer_t *buf, const uint8_t *data, rt_size_t len)
{
	if (pb_encode_varint(buf, len) != RT_EOK)
	{
		return -RT_ENOMEM;
	}
	return pb_buffer_append(buf, data, len);
}

static rt_err_t pb_encode_string(pb_buffer_t *buf, uint32_t field_number, const char *str)
{
	if (!str || !str[0])
	{
		return RT_EOK;
	}
	if (pb_encode_key(buf, field_number, 2) != RT_EOK)
	{
		return -RT_ENOMEM;
	}
	return pb_encode_length_delimited(buf, (const uint8_t *)str, strlen(str));
}

static rt_err_t pb_encode_bytes(pb_buffer_t *buf, uint32_t field_number, const uint8_t *data, rt_size_t len)
{
	if (!data || !len)
	{
		return RT_EOK;
	}
	if (pb_encode_key(buf, field_number, 2) != RT_EOK)
	{
		return -RT_ENOMEM;
	}
	return pb_encode_length_delimited(buf, data, len);
}

static rt_err_t pb_encode_bool(pb_buffer_t *buf, uint32_t field_number, int value)
{
	if (pb_encode_key(buf, field_number, 0) != RT_EOK)
	{
		return -RT_ENOMEM;
	}
	return pb_encode_varint(buf, value ? 1 : 0);
}

static rt_err_t pb_encode_int(pb_buffer_t *buf, uint32_t field_number, int64_t value)
{
	if (pb_encode_key(buf, field_number, 0) != RT_EOK)
	{
		return -RT_ENOMEM;
	}
	return pb_encode_varint(buf, (uint64_t)value);
}

static rt_err_t pb_encode_file_info(pb_buffer_t *buf, const file_info_t *info)
{
	pb_buffer_t inner = {0};
	if (pb_encode_string(&inner, 1, info->name) != RT_EOK ||
		pb_encode_string(&inner, 2, info->path) != RT_EOK ||
		pb_encode_string(&inner, 3, info->type) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (info->size >= 0 && pb_encode_int(&inner, 4, info->size) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_string(&inner, 5, info->last_modified) != RT_EOK ||
		pb_encode_string(&inner, 6, info->permissions) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_bool(&inner, 7, info->is_readonly) != RT_EOK ||
		pb_encode_string(&inner, 8, info->mime_type) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_key(buf, 3, 2) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_length_delimited(buf, inner.data, inner.length) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	rt_free(inner.data);
	return RT_EOK;
}

static rt_err_t pb_encode_server_info(pb_buffer_t *buf, const server_info_t *info)
{
	pb_buffer_t inner = {0};
	if (pb_encode_string(&inner, 1, info->name) != RT_EOK ||
		pb_encode_string(&inner, 2, info->version) != RT_EOK ||
		pb_encode_string(&inner, 3, info->protocol) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_string(&inner, 4, "protobuf") != RT_EOK ||
		pb_encode_string(&inner, 5, info->root_dir) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_int(&inner, 6, info->max_file_size) != RT_EOK ||
		pb_encode_int(&inner, 7, info->chunk_size) != RT_EOK ||
		pb_encode_int(&inner, 8, info->concurrent_ops) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_key(buf, 15, 2) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	if (pb_encode_length_delimited(buf, inner.data, inner.length) != RT_EOK)
	{
		rt_free(inner.data);
		return -RT_ENOMEM;
	}
	rt_free(inner.data);
	return RT_EOK;
}

static rt_err_t pb_decode_varint(const uint8_t *data, rt_size_t length, rt_size_t *offset, uint64_t *value)
{
	uint64_t result = 0;
	uint32_t shift = 0;
	while (*offset < length)
	{
		uint8_t byte = data[(*offset)++];
		result |= ((uint64_t)(byte & 0x7F)) << shift;
		if (!(byte & 0x80))
		{
			*value = result;
			return RT_EOK;
		}
		shift += 7;
		if (shift > 63)
		{
			return -RT_ERROR;
		}
	}
	return -RT_EEMPTY;
}

static rt_err_t pb_decode_length(const uint8_t *data, rt_size_t length, rt_size_t *offset, rt_size_t *out_len)
{
	uint64_t val = 0;
	rt_err_t ret = pb_decode_varint(data, length, offset, &val);
	if (ret != RT_EOK)
	{
		return ret;
	}
	*out_len = (rt_size_t)val;
	if (*offset + *out_len > length)
	{
		return -RT_ERROR;
	}
	return RT_EOK;
}

static void string_copy(char *dest, rt_size_t dest_size, const uint8_t *data, rt_size_t len)
{
	rt_size_t copy_len = (len < dest_size - 1) ? len : (dest_size - 1);
	memcpy(dest, data, copy_len);
	dest[copy_len] = '\0';
}

static int parse_int_string(const char *str, int fallback)
{
	if (!str || !str[0])
	{
		return fallback;
	}
	int sign = 1;
	const char *cursor = str;
	if (*cursor == '-')
	{
		sign = -1;
		cursor++;
	}
	int value = 0;
	while (*cursor && isdigit((unsigned char)*cursor))
	{
		value = value * 10 + (*cursor - '0');
		cursor++;
	}
	return value * sign;
}

static void apply_option(unified_request_t *request, const char *key, const char *value)
{
	if (strcmp(key, "action") == 0)
	{
		strncpy(request->options.action, value, sizeof(request->options.action) - 1);
	}
	else if (strcmp(key, "sessionId") == 0)
	{
		strncpy(request->options.session_id, value, sizeof(request->options.session_id) - 1);
	}
	else if (strcmp(key, "chunkIndex") == 0)
	{
		request->options.chunk_index = parse_int_string(value, -1);
	}
	else if (strcmp(key, "chunkSize") == 0)
	{
		request->options.chunk_size = parse_int_string(value, -1);
	}
	else if (strcmp(key, "totalChunks") == 0)
	{
		request->options.total_chunks = parse_int_string(value, -1);
	}
	else if (strcmp(key, "newPath") == 0 || strcmp(key, "targetPath") == 0 || strcmp(key, "destinationPath") == 0)
	{
		strncpy(request->target, value, sizeof(request->target) - 1);
	}
	else if (strcmp(key, "resume") == 0)
	{
		request->options.resume_flag = parse_int_string(value, 0);
	}
}

rt_err_t unified_request_decode(const uint8_t *buffer, rt_size_t length, unified_request_t *out_request)
{
	if (!buffer || !out_request)
	{
		return -RT_ERROR;
	}
	memset(out_request, 0, sizeof(*out_request));
	out_request->operation = OP_UNKNOWN;
	out_request->options.chunk_index = -1;
	out_request->options.chunk_size = -1;
	out_request->options.total_chunks = -1;
	out_request->chunk_index = -1;
	out_request->total_chunks = -1;
	out_request->chunk_size = 0;
	out_request->file_size = -1;
	out_request->options.resume_flag = 0;

	rt_size_t offset = 0;
	while (offset < length)
	{
		uint64_t key = 0;
		if (pb_decode_varint(buffer, length, &offset, &key) != RT_EOK)
		{
			break;
		}
		uint32_t field = (uint32_t)(key >> 3);
		uint8_t wire = (uint8_t)(key & 0x07);
		if (wire == 0)
		{
			uint64_t value = 0;
			if (pb_decode_varint(buffer, length, &offset, &value) != RT_EOK)
			{
				break;
			}
			switch (field)
			{
			case 1:
				out_request->operation = (operation_code_t)value;
				break;
			case 7:
				out_request->options.resume_flag = (int)value;
				break;
			case 8:
				out_request->chunk_index = (int32_t)value;
				break;
			case 9:
				out_request->total_chunks = (int32_t)value;
				break;
			case 15:
				out_request->file_size = (int64_t)value;
				break;
			case 17:
				out_request->chunk_size = (int32_t)value;
				break;
			default:
				break;
			}
		}
		else if (wire == 2)
		{
			rt_size_t len = 0;
			if (pb_decode_length(buffer, length, &offset, &len) != RT_EOK)
			{
				break;
			}
			const uint8_t *data_ptr = &buffer[offset];
			switch (field)
			{
			case 2:
				string_copy(out_request->path, sizeof(out_request->path), data_ptr, len);
				break;
			case 3:
				string_copy(out_request->name, sizeof(out_request->name), data_ptr, len);
				break;
			case 4:
				if (out_request->data)
				{
					rt_free(out_request->data);
				}
				out_request->data = (uint8_t *)rt_malloc(len);
				if (out_request->data)
				{
					memcpy(out_request->data, data_ptr, len);
					out_request->data_length = len;
				}
				break;
			case 5:
				string_copy(out_request->target, sizeof(out_request->target), data_ptr, len);
				break;
			case 6:
			{
				rt_size_t map_offset = 0;
				while (map_offset < len)
				{
					uint64_t entry_key = 0;
					if (pb_decode_varint(data_ptr, len, &map_offset, &entry_key) != RT_EOK)
					{
						break;
					}
					uint32_t entry_field = (uint32_t)(entry_key >> 3);
					uint8_t entry_wire = (uint8_t)(entry_key & 0x07);
					if (entry_wire != 2)
					{
						if (entry_wire == 0)
						{
							uint64_t dummy;
							if (pb_decode_varint(data_ptr, len, &map_offset, &dummy) != RT_EOK)
							{
								break;
							}
						}
						else
						{
							break;
						}
						continue;
					}
					rt_size_t str_len = 0;
					if (pb_decode_length(data_ptr, len, &map_offset, &str_len) != RT_EOK)
					{
						break;
					}
					const uint8_t *str_ptr = &data_ptr[map_offset];
					char temp[128] = {0};
					string_copy(temp, sizeof(temp), str_ptr, str_len);
					map_offset += str_len;
					if (entry_field == 1)
					{
						char key_buf[128] = {0};
						strncpy(key_buf, temp, sizeof(key_buf) - 1);
						/* 读取 value */
						if (map_offset < len)
						{
							uint64_t value_key = 0;
							if (pb_decode_varint(data_ptr, len, &map_offset, &value_key) != RT_EOK)
							{
								break;
							}
							uint32_t value_field = (uint32_t)(value_key >> 3);
							uint8_t value_wire = (uint8_t)(value_key & 0x07);
							if (value_field == 2 && value_wire == 2)
							{
								rt_size_t value_len = 0;
								if (pb_decode_length(data_ptr, len, &map_offset, &value_len) != RT_EOK)
								{
									break;
								}
								char value_buf[256] = {0};
								string_copy(value_buf, sizeof(value_buf), &data_ptr[map_offset], value_len);
								map_offset += value_len;
								apply_option(out_request, key_buf, value_buf);
							}
						}
					}
				}
				break;
			}
			case 10:
				/* chunkHash */
				break;
			case 11:
				string_copy(out_request->client_id, sizeof(out_request->client_id), data_ptr, len);
				break;
			case 12:
				string_copy(out_request->version, sizeof(out_request->version), data_ptr, len);
				break;
			case 14:
				if (!out_request->name[0])
				{
					string_copy(out_request->name, sizeof(out_request->name), data_ptr, len);
				}
				break;
			case 16:
				/* checksum */
				break;
			case 18:
				/* preferredFormat */
				break;
			case 17:
				/* chunkSize already via varint, ignore duplicate */
				break;
			default:
				break;
			}
			offset += len;
		}
		else
		{
			/* 跳过不支持的 wire 类型 */
			if (wire == 1)
			{
				offset += 8;
			}
			else if (wire == 5)
			{
				offset += 4;
			}
		}
	}

	if (out_request->chunk_size == 0)
	{
		out_request->chunk_size = out_request->options.chunk_size;
	}
	if (out_request->chunk_index == 0 && out_request->options.chunk_index > 0)
	{
		out_request->chunk_index = out_request->options.chunk_index;
	}
	if (out_request->total_chunks == 0 && out_request->options.total_chunks > 0)
	{
		out_request->total_chunks = out_request->options.total_chunks;
	}
	if (!out_request->target[0] && out_request->options.session_id[0])
	{
		/* 无需处理 */
	}
	return RT_EOK;
}

rt_err_t unified_response_encode(const unified_response_t *response, uint8_t **out_buffer, rt_size_t *out_length)
{
	if (!response || !out_buffer || !out_length)
	{
		return -RT_ERROR;
	}
	pb_buffer_t buf = {0};
	if (response->success && pb_encode_bool(&buf, 1, response->success) != RT_EOK)
	{
		goto fail;
	}
	if (response->message[0] && pb_encode_string(&buf, 2, response->message) != RT_EOK)
	{
		goto fail;
	}
	for (int i = 0; i < response->file_count; i++)
	{
		if (pb_encode_file_info(&buf, &response->files[i]) != RT_EOK)
		{
			goto fail;
		}
	}
	if (response->data && response->data_length > 0)
	{
		if (pb_encode_bytes(&buf, 4, response->data, response->data_length) != RT_EOK)
		{
			goto fail;
		}
	}
	if (response->is_chunk && pb_encode_bool(&buf, 5, response->is_chunk) != RT_EOK)
	{
		goto fail;
	}
	if (response->chunk_index >= 0 && pb_encode_int(&buf, 6, response->chunk_index) != RT_EOK)
	{
		goto fail;
	}
	if (response->total_chunks >= 0 && pb_encode_int(&buf, 7, response->total_chunks) != RT_EOK)
	{
		goto fail;
	}
	if (response->file_size >= 0 && pb_encode_int(&buf, 10, response->file_size) != RT_EOK)
	{
		goto fail;
	}
	if (response->progress_percent >= 0 && pb_encode_int(&buf, 11, response->progress_percent) != RT_EOK)
	{
		goto fail;
	}
	if (response->status[0] && pb_encode_string(&buf, 12, response->status) != RT_EOK)
	{
		goto fail;
	}
	if (response->session_id[0] && pb_encode_string(&buf, 17, response->session_id) != RT_EOK)
	{
		goto fail;
	}
	if (response->accepted_chunk_size > 0 && pb_encode_int(&buf, 18, response->accepted_chunk_size) != RT_EOK)
	{
		goto fail;
	}
	if (response->supports_resume && pb_encode_bool(&buf, 19, response->supports_resume) != RT_EOK)
	{
		goto fail;
	}
	if (response->done_flag && pb_encode_bool(&buf, 20, response->done_flag) != RT_EOK)
	{
		goto fail;
	}
	if (response->server_info.name[0] && pb_encode_server_info(&buf, &response->server_info) != RT_EOK)
	{
		goto fail;
	}

	*out_buffer = buf.data;
	*out_length = buf.length;
	return RT_EOK;

fail:
	rt_free(buf.data);
	return -RT_ENOMEM;
}
