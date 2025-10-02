#ifndef FILE_MANAGER_H
#define FILE_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum FileEntryType
{
	FILE_ENTRY_FILE = 0,
	FILE_ENTRY_DIRECTORY = 1
} FileEntryType;

typedef struct FileInfo
{
	char name[256];
	char path[512];
	FileEntryType type;
	uint64_t size;
	char last_modified[64];
	char permissions[8];
	int is_readonly;
	char mime_type[64];
} FileInfo;

int file_manager_init(const char *root_dir);
void file_manager_shutdown(void);
const char *file_manager_root(void);

int file_manager_get_absolute(const char *relative, char *buffer, size_t capacity);
int file_manager_normalize(char *path, size_t capacity);

int file_manager_list(const char *relative_path, FileInfo **infos, size_t *count);
void file_manager_free_list(FileInfo *infos);

int file_manager_get_info(const char *relative_path, FileInfo *info);
int file_manager_read_file(const char *relative_path, uint8_t **data, size_t *size);
int file_manager_write_file(const char *relative_path, const uint8_t *data, size_t size);
int file_manager_create_directory(const char *parent, const char *name);
int file_manager_delete(const char *relative_path);
int file_manager_rename(const char *old_path, const char *new_path, int allow_overwrite);
int file_manager_ensure_parent_dir(const char *relative_path);

#ifdef __cplusplus
}
#endif

#endif /* FILE_MANAGER_H */
