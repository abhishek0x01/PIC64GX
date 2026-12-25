#ifndef IMX219_IMX219_H
#define IMX219_IMX219_H

#include <stdint.h>
#include <stddef.h>
#include "drivers/mss/mss_i2c/mss_i2c.h"
#include "drivers/mss/mss_mmuart/mss_uart.h"

/* Default hardware anchors (DS50003724B); override via compiler -D if needed */
#ifndef IMX219_I2C_INSTANCE
#define IMX219_I2C_INSTANCE          (&g_mss_i2c1_lo)
#endif

#ifndef IMX219_I2C_SELF_ADDR
#define IMX219_I2C_SELF_ADDR         0x22u
#endif

#ifndef IMX219_I2C_ADDR
#define IMX219_I2C_ADDR              0x10u
#endif

/* PIC64GX Curiosity Kit Video Pipeline base addresses (F0 region) */
#ifndef IMX219_VDMA_WR_BASE
#define IMX219_VDMA_WR_BASE          0x60000000u
#endif

#ifndef IMX219_CSI2_BASE
#define IMX219_CSI2_BASE             0x60001000u
#endif

#ifndef IMX219_IMG_ENH_BASE
#define IMX219_IMG_ENH_BASE          0x60004000u
#endif

#ifndef IMX219_IMG_SCAL_BASE
#define IMX219_IMG_SCAL_BASE         0x60005000u
#endif

/* Non-cached DDR alias (0xC000_0000..0xCFFF_FFFF) to avoid stale cache reads */
#ifndef IMX219_DDR_NC_FB0
#define IMX219_DDR_NC_FB0            0xC8000000u
#endif

#ifndef IMX219_DDR_NC_FB1
#define IMX219_DDR_NC_FB1            0xC8400000u
#endif

/* CSI2RX register offsets (DS50003724B Table 6-40) */
#define CSI2_OFF_IP_VER              0x00u   /* Expected 0x050000 (v5.0.0) */
#define CSI2_OFF_CTRL_REG            0x04u
#define CSI2_OFF_LANE_CONFIG         0x08u   /* [3:0] lanes, [7:4] max lanes */
#define CSI2_OFF_DATA_WIDTH          0x0Cu   /* 8, 10, 12, 14, 16, 24 */
#define CSI2_OFF_FRAME_RES           0x20u
#define CSI2_OFF_GIE                 0x24u
#define CSI2_OFF_ISR                 0x28u   /* W1C */
#define CSI2_OFF_IER                 0x2Cu
#define CSI2_OFF_CLK_STATUS          0x30u
#define CSI2_OFF_WORD_COUNT          0x58u
#define CSI2_OFF_DATA_TYPE           0x5Cu
#define CSI2_OFF_CAM_LANES_CFG       0x60u

/* VDMA write register offsets (DS50003724B Table 6-38) */
#define VDMA_OFF_IP_VER              0x00u
#define VDMA_OFF_CTRL_REG            0x04u
#define VDMA_OFF_GIE                 0x08u
#define VDMA_OFF_ISR                 0x0Cu   /* W1C; bit 0 = EOF */
#define VDMA_OFF_IEN                 0x10u
#define VDMA_OFF_BUF_ADDR_FIFO       0x1Cu   /* Bits [37:6], lower 6 bits 0 */
#define VDMA_OFF_FRAME_SIZE_FIFO     0x24u

typedef enum {
    IMX219_MODE_STILL = 0,
    IMX219_MODE_STREAM
} IMX219_mode_t;

typedef struct {
    uintptr_t phys_addr;
    uint32_t  bytes;
    uint16_t  width;
    uint16_t  height;
    uint8_t   ready;
} IMX219_frame_t;

typedef struct {
    uint32_t csi_clk_status;
    uint32_t csi_isr;
    uint32_t csi_frame_res;
    uint32_t csi_data_type;
    uint32_t vdma_isr;
    uint32_t vdma_frame_bytes;
} IMX219_diag_t;

int  IMX219_Init(mss_uart_instance_t *log_uart, uint16_t width, uint16_t height);
int  IMX219_ProbeId(uint16_t *chip_id);
int  IMX219_WriteReg16(uint16_t reg, uint8_t val);
int  IMX219_ReadReg16(uint16_t reg, uint8_t *val);

/* Stage 1: single still capture into FB0 */
int  IMX219_CaptureStill(IMX219_frame_t *out_frame, uint32_t poll_timeout);

/* Stage 2: double-buffered streaming (FB0 <-> FB1) */
void IMX219_StreamStart(uint8_t lanes, uint8_t data_type);
void IMX219_StreamStop(void);
int  IMX219_StreamPollFrame(IMX219_frame_t *out_frame);

/* Conversion helper for SPI ILI9488 preview (nearest-neighbor RGB888 -> RGB565) */
void IMX219_Rgb888ToRgb565Scaled(const uint8_t *src, uint16_t src_w, uint16_t src_h,
                                 uint16_t *dst, uint16_t dst_w, uint16_t dst_h);

void IMX219_GetDiag(IMX219_diag_t *diag);

#endif /* IMX219_IMX219_H */
