/**
 * @file unified_codec.h
 * @brief 提供统一请求/响应的 Protobuf 编解码函数。
 */

#ifndef UNIFIED_CODEC_H__
#define UNIFIED_CODEC_H__

#include <rtthread.h>
#include <stdint.h>
#include "protocol/unified_message.h"

#ifdef __cplusplus
extern "C" {
#endif

rt_err_t unified_request_decode(const uint8_t *buffer, rt_size_t length, unified_request_t *out_request);
rt_err_t unified_response_encode(const unified_response_t *response, uint8_t **out_buffer, rt_size_t *out_length);

#ifdef __cplusplus
}
#endif

#endif /* UNIFIED_CODEC_H__ */

