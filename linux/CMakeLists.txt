cmake_minimum_required(VERSION 3.16)

project(tcp_file_server_c LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

list(APPEND SERVER_CORE_SOURCES
	src/logger.c
	src/platform.c
	src/server_config.c
	src/file_manager.c
	src/session_manager.c
	src/protocol_common.c
	src/tcp_handler.c
)

add_library(server_core STATIC ${SERVER_CORE_SOURCES})
target_include_directories(server_core PUBLIC include)

if(WIN32)
	target_link_libraries(server_core PRIVATE ws2_32)
else()
	find_package(Threads REQUIRED)
	target_link_libraries(server_core PRIVATE Threads::Threads)
endif()

add_executable(tcp_file_server src/main.c)
target_link_libraries(tcp_file_server PRIVATE server_core)

if(NOT WIN32)
	target_link_libraries(tcp_file_server PRIVATE Threads::Threads)
endif()

install(TARGETS tcp_file_server RUNTIME DESTINATION bin)
