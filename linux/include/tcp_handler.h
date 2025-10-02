#ifndef TCP_HANDLER_H
#define TCP_HANDLER_H

#include "server_config.h"

#ifdef __cplusplus
extern "C" {
#endif

int tcp_server_run(const ServerConfig *config);

#ifdef __cplusplus
}
#endif

#endif /* TCP_HANDLER_H */
