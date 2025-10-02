#include <rtthread.h>
#include <rtdbg.h>
#include <string.h>
#include <stdlib.h>
#include "protocol/frame_codec.h"

static uint8_t crc_table[256];
static int crc_ready = 0;

static void crc8_build_table(void)
{
	if (crc_ready)
	{
		return;
	}
	for (int value = 0; value < 256; value++)
	{
		uint8_t crc = (uint8_t)value;
		for (int i = 0; i < 8; i++)
		{
			if (crc & 0x80)
			{
				crc = (uint8_t)((crc << 1) ^ 0x07u);
			}
			else
			{
				crc <<= 1;
			}
		}
		crc_table[value] = crc;
	}
	crc_ready = 1;
}

uint8_t frame_crc8(const uint8_t *data, rt_size_t length)
{
	crc8_build_table();
	uint8_t crc = 0x00;
	for (rt_size_t i = 0; i < length; i++)
	{
		crc = crc_table[crc ^ data[i]];
	}
	return crc;
}

void frame_packet_destroy(frame_packet_t *frame)
{
	if (!frame)
	{
		return;
	}
	if (frame->data)
	{
		rt_free(frame->data);
	}
	rt_free(frame);
}

static uint16_t read_u16_le(const uint8_t *ptr)
{
	return (uint16_t)(ptr[0] | (ptr[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *ptr)
{
	return (uint32_t)(ptr[0] | (ptr[1] << 8) | (ptr[2] << 16) | (ptr[3] << 24));
}

rt_err_t frame_packet_decode(const uint8_t *buffer, rt_size_t length,
				rt_size_t *consumed, frame_packet_t **out_frame)
{
	if (!buffer || !consumed || !out_frame)
	{
		return -RT_ERROR;
	}
	*consumed = 0;
	*out_frame = RT_NULL;

	if (length < 13)
	{
		return -RT_EEMPTY;
	}

	rt_size_t offset = 0;
	while (offset + 1 < length)
	{
		uint16_t magic = read_u16_le(&buffer[offset]);
		if (magic == FRAME_MAGIC_HEAD)
		{
			break;
		}
		offset++;
	}

	if (offset + 1 >= length)
	{
		return -RT_EEMPTY;
	}

	if (offset > 0)
	{
		*consumed = offset;
		return -RT_TRY_AGAIN;
	}

	if (length < 13)
	{
		return -RT_EEMPTY;
	}

	uint32_t data_length = read_u32_le(&buffer[2]);
	if (data_length > (8 * 1024 * 1024))
	{
		return -RT_ERROR;
	}
	uint32_t total_length = 2 + 4 + 2 + 1 + 1 + data_length + 1 + 2;
	if (length < total_length)
	{
		return -RT_EEMPTY;
	}

	frame_packet_t *frame = (frame_packet_t *)rt_malloc(sizeof(frame_packet_t));
	if (!frame)
	{
		return -RT_ENOMEM;
	}
	memset(frame, 0, sizeof(*frame));
	frame->sequence = read_u16_le(&buffer[6]);
	frame->command = buffer[8];
	frame->format = buffer[9];
	frame->data_length = data_length;

	if (data_length > 0)
	{
		frame->data = (uint8_t *)rt_malloc(data_length);
		if (!frame->data)
		{
			frame_packet_destroy(frame);
			return -RT_ENOMEM;
		}
		memcpy(frame->data, &buffer[10], data_length);
	}

	uint8_t crc_in = buffer[10 + data_length];
	uint8_t crc_calculated = frame_crc8(&buffer[2], 8 + data_length);
	if (crc_in != crc_calculated)
	{
		LOG_W("crc mismatch: %02X vs %02X", crc_in, crc_calculated);
	}

	uint16_t tail = read_u16_le(&buffer[11 + data_length]);
	if (tail != FRAME_MAGIC_TAIL)
	{
		frame_packet_destroy(frame);
		return -RT_ERROR;
	}

	*out_frame = frame;
	*consumed = total_length;
	return RT_EOK;
}

rt_err_t frame_packet_encode(const frame_packet_t *frame, uint8_t **out_buffer,
				rt_size_t *out_length)
{
	if (!frame || !out_buffer || !out_length)
	{
		return -RT_ERROR;
	}

	uint32_t data_length = frame->data_length;
	uint32_t total_length = 2 + 4 + 2 + 1 + 1 + data_length + 1 + 2;
	uint8_t *buffer = (uint8_t *)rt_malloc(total_length);
	if (!buffer)
	{
		return -RT_ENOMEM;
	}

	buffer[0] = 0xAA;
	buffer[1] = 0x55;
	buffer[2] = (uint8_t)(data_length & 0xFF);
	buffer[3] = (uint8_t)((data_length >> 8) & 0xFF);
	buffer[4] = (uint8_t)((data_length >> 16) & 0xFF);
	buffer[5] = (uint8_t)((data_length >> 24) & 0xFF);
	buffer[6] = (uint8_t)(frame->sequence & 0xFF);
	buffer[7] = (uint8_t)((frame->sequence >> 8) & 0xFF);
	buffer[8] = frame->command;
	buffer[9] = frame->format;
	if (data_length > 0 && frame->data)
	{
		memcpy(&buffer[10], frame->data, data_length);
	}
	uint8_t crc = frame_crc8(&buffer[2], 8 + data_length);
	buffer[10 + data_length] = crc;
	buffer[11 + data_length] = 0x55;
	buffer[12 + data_length] = 0xAA;

	*out_buffer = buffer;
	*out_length = total_length;
	return RT_EOK;
}
