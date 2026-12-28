// No files here: these tests are about the pictures from the Pi. Those from the stick are tested in tft/test
#pragma once
#include <stdint.h>
typedef unsigned int UINT;
typedef enum { FR_OK, FR_NO_FILE } FRESULT;
typedef struct { uint32_t at; } FIL;
typedef struct { uint32_t fsize; uint16_t fdate, ftime; } FILINFO;
#define FA_OPEN_EXISTING 0
#define FA_READ 1
#define f_open(f, path, how)     ((void) (f), (void) (path), FR_NO_FILE)
#define f_read(f, buf, size, n)  (*(n) = 0, FR_NO_FILE)
#define f_close(f)               FR_OK
#define f_lseek(f, at)           FR_OK
#define f_tell(f)                0
#define f_size(f)                0
#define f_stat(path, info)       ((void) (path), memset(info, 0, sizeof(*(info))), FR_NO_FILE)
