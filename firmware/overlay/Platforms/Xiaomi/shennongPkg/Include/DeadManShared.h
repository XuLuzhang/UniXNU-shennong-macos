// SPDX-License-Identifier: MIT
#ifndef DEAD_MAN_SHARED_H_
#define DEAD_MAN_SHARED_H_

#define DEAD_MAN_SHIM_TIMEOUT_MS  30000
#define DEAD_MAN_DLOAD_ADDR       0x1FD9000
#define DEAD_MAN_DLOAD_MASK       0x30
#define DEAD_MAN_SCM_IO_READ      0xC2000501
#define DEAD_MAN_SCM_IO_WRITE     0xC2000502
#define DEAD_MAN_SCM_SDI_CONFIG   0x42000109
#define DEAD_MAN_SCM_INTERRUPTED  1
/* Xiaomi 14 Pro (shennong) Display_Reserved from xbl_config_a & live FDT */
#define DEAD_MAN_BAND_BASE        0xFC400000
/* 64 rows at 1440 * 4 = 5760 bytes per row */
#define DEAD_MAN_BAND_BYTES       0x5A000
#define DEAD_MAN_BAND_SHIM_ARM    0
#define DEAD_MAN_BAND_SHIM_COPY   1
#define DEAD_MAN_BAND_SEC_ENTRY   2
#define DEAD_MAN_BAND_SEC_C       3
#define DEAD_MAN_BAND_SEC_ARM     4
#define DEAD_MAN_BAND_SEC_SMMU    5
#define DEAD_MAN_BAND_GREEN       0xFF00FF00
#define DEAD_MAN_BAND_BLUE        0xFF0000FF
#define DEAD_MAN_BAND_CYAN        0xFF00FFFF
#define DEAD_MAN_BAND_YELLOW      0xFFFFFF00
#define DEAD_MAN_BAND_MAGENTA     0xFFFF00FF
#define DEAD_MAN_BAND_ORANGE      0xFFFF8000
#define DEAD_MAN_BAND_RED         0xFFFF0000
#define DEAD_MAN_BAND_WHITE       0xFFFFFFFF

#endif
