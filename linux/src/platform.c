#include "platform.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>

static int g_winsock_initialized = 0;

int platform_initialize(void)
{
	if (g_winsock_initialized)
		return 0;
	WSADATA data;
	int result = WSAStartup(MAKEWORD(2, 2), &data);
	if (result == 0)
		g_winsock_initialized = 1;
	return result ? -1 : 0;
}

void platform_cleanup(void)
{
	if (g_winsock_initialized)
	{
		WSACleanup();
		g_winsock_initialized = 0;
	}
}

int platform_close_socket(socket_handle handle)
{
	if (handle == INVALID_SOCKET)
		return 0;
	return closesocket(handle);
}

int platform_last_error(void)
{
	return WSAGetLastError();
}

const char *platform_error_message(int code)
{
	static char buffer[256];
	FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL,
		code,
		MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
		buffer,
		sizeof(buffer),
		NULL);
	return buffer;
}

void platform_sleep_ms(unsigned int milliseconds)
{
	Sleep(milliseconds);
}

int platform_set_reuse(socket_handle handle)
{
	BOOL enable = TRUE;
	return setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, (const char *)&enable, sizeof(enable));
}

struct thread_start_context
{
	thread_proc func;
	void *context;
};

static unsigned __stdcall platform_thread_adapter(void *param)
{
	struct thread_start_context *ctx = (struct thread_start_context *)param;
	thread_proc func = ctx->func;
	void *user_context = ctx->context;
	free(ctx);
	func(user_context);
	return 0;
}

int platform_create_thread(thread_handle *handle, thread_proc proc, void *context)
{
	struct thread_start_context *ctx = (struct thread_start_context *)malloc(sizeof(*ctx));
	if (!ctx)
		return ENOMEM;
	ctx->func = proc;
	ctx->context = context;
	uintptr_t h = _beginthreadex(NULL, 0, platform_thread_adapter, ctx, 0, NULL);
	if (h == 0)
	{
		free(ctx);
		return errno ? errno : EAGAIN;
	}
	*handle = (HANDLE)h;
	return 0;
}

void platform_detach_thread(thread_handle handle)
{
	if (handle)
	{
		CloseHandle(handle);
	}
}

#else /* POSIX */

#include <time.h>

int platform_initialize(void)
{
	return 0;
}

void platform_cleanup(void)
{
}

int platform_close_socket(socket_handle handle)
{
	if (handle < 0)
		return 0;
	return close(handle);
}

int platform_last_error(void)
{
	return errno;
}

const char *platform_error_message(int code)
{
	return strerror(code);
}

void platform_sleep_ms(unsigned int milliseconds)
{
	struct timespec ts;
	ts.tv_sec = milliseconds / 1000;
	ts.tv_nsec = (long)(milliseconds % 1000) * 1000000L;
	nanosleep(&ts, NULL);
}

int platform_set_reuse(socket_handle handle)
{
	int enable = 1;
	return setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &enable, sizeof(enable));
}

int platform_create_thread(thread_handle *handle, thread_proc proc, void *context)
{
	return pthread_create(handle, NULL, proc, context);
}

void platform_detach_thread(thread_handle handle)
{
	pthread_detach(handle);
}

#endif
