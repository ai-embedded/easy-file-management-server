#ifndef PLATFORM_H
#define PLATFORM_H

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
typedef SOCKET socket_handle;
typedef HANDLE thread_handle;
#ifndef ssize_t
#define ssize_t SSIZE_T
#endif
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
typedef int socket_handle;
typedef pthread_t thread_handle;
#endif

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int platform_initialize(void);
void platform_cleanup(void);
int platform_close_socket(socket_handle handle);
int platform_last_error(void);
const char *platform_error_message(int code);
void platform_sleep_ms(unsigned int milliseconds);
int platform_set_reuse(socket_handle handle);

typedef void *(*thread_proc)(void *);

int platform_create_thread(thread_handle *handle, thread_proc proc, void *context);
void platform_detach_thread(thread_handle handle);

#ifdef __cplusplus
}
#endif

#endif /* PLATFORM_H */
