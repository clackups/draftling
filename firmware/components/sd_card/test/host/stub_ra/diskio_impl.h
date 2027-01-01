#pragma once
#include <stdint.h>
#include "sdmmc_cmd.h"
typedef unsigned char BYTE, DSTATUS;
typedef unsigned short WORD;
typedef unsigned int UINT;
typedef uint32_t DWORD;
typedef enum { RES_OK, RES_ERROR, RES_WRPRT, RES_NOTRDY, RES_PARERR } DRESULT;
#define STA_NOINIT 1
#define CTRL_SYNC 0
#define GET_SECTOR_COUNT 1
#define GET_SECTOR_SIZE 2
#define CTRL_TRIM 4
#define FF_USE_TRIM 1
typedef struct {
    DSTATUS (*init)(unsigned char);
    DSTATUS (*status)(unsigned char);
    DRESULT (*read)(unsigned char, unsigned char *, uint32_t, UINT);
    DRESULT (*write)(unsigned char, const unsigned char *, uint32_t, UINT);
    DRESULT (*ioctl)(unsigned char, unsigned char, void *);
} ff_diskio_impl_t;
void ff_diskio_register(BYTE, const ff_diskio_impl_t *);
