#include <rtthread.h>
#include <string.h>
#include <stdlib.h>
#include "protocol/unified_message.h"

unified_request_t *unified_request_create(void)
{
	unified_request_t *req = (unified_request_t *)rt_malloc(sizeof(unified_request_t));
	if (!req)
	{
		return RT_NULL;
	}
	memset(req, 0, sizeof(*req));
	return req;
}

void unified_request_destroy(unified_request_t *request)
{
	if (!request)
	{
		return;
	}
	if (request->data)
	{
		rt_free(request->data);
	}
	rt_free(request);
}

unified_response_t *unified_response_create(void)
{
	unified_response_t *resp = (unified_response_t *)rt_malloc(sizeof(unified_response_t));
	if (!resp)
	{
		return RT_NULL;
	}
	memset(resp, 0, sizeof(*resp));
	resp->success = 0;
	resp->chunk_index = -1;
	resp->total_chunks = -1;
	resp->accepted_chunk_size = 0;
	resp->progress_percent = -1;
	resp->file_size = -1;
	return resp;
}

void unified_response_destroy(unified_response_t *response)
{
	if (!response)
	{
		return;
	}
	if (response->files)
	{
		rt_free(response->files);
	}
	if (response->data)
	{
		rt_free(response->data);
	}
	rt_free(response);
}
