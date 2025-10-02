/**
 * @file frame_codec.h
 * @brief 定义统一帧协议的数据结构与解析/拼装接口。
 */

#ifndef FRAME_CODEC_H__
#define FRAME_CODEC_H__

#include <rtthread.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 协议魔数 */
#define FRAME_MAGIC_HEAD	(0xAA55)
#define FRAME_MAGIC_TAIL	(0x55AA)

/** 数据格式：仅支持 Protobuf */
#define FRAME_FORMAT_PROTOBUF	(0x02u)

/**
 * @brief 通用帧结构。
 */
typedef struct frame_packet
{
	uint16_t sequence;
	uint8_t command;
	uint8_t format;
	uint32_t data_length;
	uint8_t *data;
} frame_packet_t;

/**
 * @brief 尝试从 buffer 中解析出一帧。
 *
 * @param buffer		输入缓冲区指针
 * @param length		输入缓冲区可用字节数
 * @param consumed	输出参数，成功时返回已消费字节数
 * @param out_frame	输出参数，成功时返回解析结果，需要调用 frame_packet_destroy 释放
 *
 * @return RT_EOK 解析成功；负值表示错误或数据不足
 */
rt_err_t frame_packet_decode(const uint8_t *buffer, rt_size_t length,
				rt_size_t *consumed, frame_packet_t **out_frame);

/**
 * @brief 将帧对象编码为可发送的字节流。
 *
 * @param frame		帧对象
 * @param out_buffer	输出缓冲区指针
 * @param out_length	输出长度
 *
 * @return RT_EOK 成功；其他返回值表示失败
 */
rt_err_t frame_packet_encode(const frame_packet_t *frame, uint8_t **out_buffer,
				rt_size_t *out_length);

/**
 * @brief 释放 frame_packet_t 中的动态资源。
 */
void frame_packet_destroy(frame_packet_t *frame);

/**
 * @brief 计算 CRC8 校验值。
 */
uint8_t frame_crc8(const uint8_t *data, rt_size_t length);

#ifdef __cplusplus
}
#endif

#endif /* FRAME_CODEC_H__ */

