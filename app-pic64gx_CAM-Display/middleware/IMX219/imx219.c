#include "imx219.h"
#include <stdio.h>
#include "pic64gx_hal/mss_hal.h"

/* Fallbacks in case imx219.h has not been updated with the 0x6000xxxx bases */
#ifndef IMX219_IMG_ENH_BASE
#define IMX219_IMG_ENH_BASE  0x60004000u
#endif

#ifndef IMX219_IMG_SCAL_BASE
#define IMX219_IMG_SCAL_BASE 0x60005000u
#endif

#define IMX219_TEST_W        1280u
#define IMX219_TEST_H        720u
#define IMX219_TEST_FRM_LEN  760u
#define IMX219_TEST_LINE_LEN 10344u /* ~80 ms active HS-clock window */
#define IMX219_TEST_COARSE   700u

#define PIC64GX_PLIC_PEND_BASE 0x0C001000u /* PLIC base 0x0C000000 + pending offset 0x1000 */

extern void delay_ms(uint32_t ms);

typedef struct {
    uint16_t reg;
    uint8_t  val;
} imx219_reg_t;

typedef struct {
    const char *name;
    uint8_t  op_mpy;      /* bit rate = 8 MHz * op_mpy */
    uint8_t  vt_mpy;
    uint8_t  op_div;      /* 8 = RAW8, 10 = RAW10 */
    uint8_t  fmt;         /* 0x08 = RAW8, 0x0A = RAW10 */
    uint8_t  dphy_manual; /* 0 = auto, 1 = manual */
    uint16_t tclk_post;
    uint16_t ths_prep;
    uint16_t ths_zero;
    uint16_t ths_trail;
    uint16_t tclk_trail;
    uint16_t tclk_prep;
    uint16_t tclk_zero;
    uint16_t tlpx;
} imx219_dphy_test_t;

static mss_uart_instance_t *s_log_uart = NULL;
static uint16_t s_width = IMX219_TEST_W;
static uint16_t s_height = IMX219_TEST_H;
static volatile mss_i2c_status_t s_i2c_status = MSS_I2C_IN_PROGRESS;

static uintptr_t s_slots[2] = { IMX219_DDR_NC_FB0, IMX219_DDR_NC_FB1 };
static uint32_t s_write_slot = 0u;
static uint8_t s_streaming = 0u;
static uintptr_t s_vdma_wr_base = 0x60000000u; /* Confirmed VDMA Write base */

static const imx219_dphy_test_t s_dphy_tests[] = {
    /* 1. 448 Mbps/lane RAW10 with 2x widened HS_ZERO / CLK_ZERO / CLK_POST */
    { "448M_R10_MAN2X", 56u, 56u, 10u, 0x0Au, 1u, 0x00AFu, 0x003Fu, 0x0077u, 0x003Fu, 0x003Fu, 0x003Fu, 0x00EFu, 0x002Fu },
    /* 2. 448 Mbps/lane RAW8 with 2x widened timings */
    { "448M_R8_MAN2X",  56u, 56u,  8u, 0x08u, 1u, 0x00AFu, 0x003Fu, 0x0077u, 0x003Fu, 0x003Fu, 0x003Fu, 0x00EFu, 0x002Fu },
    /* 3. 384 Mbps/lane RAW10 with 2x widened timings */
    { "384M_R10_MAN2X", 48u, 48u, 10u, 0x0Au, 1u, 0x00AFu, 0x003Fu, 0x0077u, 0x003Fu, 0x003Fu, 0x003Fu, 0x00EFu, 0x002Fu },
    /* 4. 320 Mbps/lane RAW10 with 3x widened HS_ZERO / CLK_ZERO */
    { "320M_R10_MAN3X", 40u, 40u, 10u, 0x0Au, 1u, 0x00FFu, 0x0057u, 0x00B7u, 0x0057u, 0x0057u, 0x0057u, 0x015Fu, 0x0047u },
    /* 5. 448 Mbps/lane RAW10 with tight (0.5x) timings in case auto was too long */
    { "448M_R10_TIGHT", 56u, 56u, 10u, 0x0Au, 1u, 0x0037u, 0x0017u, 0x0027u, 0x0017u, 0x0017u, 0x0017u, 0x004Fu, 0x000Fu },
};

static const imx219_reg_t s_imx219_common[] = {
    { 0x0100u, 0x00u }, /* SW standby */
    /* Access code sequence for 0x3000-0x5FFF (matches mainline Linux imx219.c) */
    { 0x30EBu, 0x05u },
    { 0x30EBu, 0x0Cu },
    { 0x300Au, 0xFFu },
    { 0x300Bu, 0xFFu },
    { 0x30EBu, 0x05u },
    { 0x30EBu, 0x09u },
    { 0x0114u, 0x01u }, /* 2-lane CSI-2 */
    { 0x012Au, 0x18u }, /* EXCK_FREQ = 24.0 MHz */
    { 0x012Bu, 0x00u },
    { 0x0301u, 0x0Au }, /* VTPXCK_DIV = 10 */
    { 0x0303u, 0x01u }, /* VTSYCK_DIV = 1 */
    { 0x0304u, 0x03u }, /* PREPLLCK_VT_DIV (24/3 = 8 MHz) */
    { 0x0305u, 0x03u }, /* PREPLLCK_OP_DIV (24/3 = 8 MHz) */
    { 0x0306u, 0x00u },
    { 0x030Bu, 0x01u }, /* OPSYCK_DIV = 1 */
    { 0x030Cu, 0x00u },
    { 0x0170u, 0x01u }, /* X_ODD_INC */
    { 0x0171u, 0x01u }, /* Y_ODD_INC */
    { 0x0174u, 0x00u }, /* Unbinned 1280x720 */
    { 0x0175u, 0x00u },
    { 0x0176u, 0x00u },
    { 0x0177u, 0x00u },
    { 0x0157u, 0xC0u }, /* Analog gain */
    { 0x0158u, 0x01u }, /* Digital gain = 1.0x */
    { 0x0159u, 0x00u },
    { 0x0600u, 0x00u }, /* Test pattern off (set 0x0601 = 0x02 for color bars) */
    { 0x0601u, 0x00u },
    /* Required Sony IMX219 D-PHY / analog init registers */
    { 0x455Eu, 0x00u },
    { 0x471Eu, 0x4Bu },
    { 0x4767u, 0x0Fu },
    { 0x4750u, 0x14u },
    { 0x4540u, 0x00u },
    { 0x47B4u, 0x14u },
    { 0x4713u, 0x30u },
    { 0x478Bu, 0x10u },
    { 0x478Fu, 0x10u },
    { 0x4793u, 0x10u },
    { 0x4797u, 0x0Eu },
    { 0x479Bu, 0x0Eu },
};

static inline volatile uint32_t *reg32(uintptr_t base, uint32_t off)
{
    return (volatile uint32_t *)(base + (uintptr_t)off);
}

static void IMX219_i2c_handler(mss_i2c_instance_t *inst, mss_i2c_status_t status)
{
    (void)inst;
    s_i2c_status = status;
}

static void IMX219_log(const char *msg)
{
    if (s_log_uart != NULL) {
        MSS_UART_polled_tx_string(s_log_uart, (const uint8_t *)msg);
    }
}

static inline void vdma_queue_addr(uintptr_t phys_addr)
{
    /* VDMA expects 38-bit address bits [37:6]; lower 6 bits are hard-coded 0 */
    *reg32(s_vdma_wr_base, VDMA_OFF_BUF_ADDR_FIFO) =
        (uint32_t)((phys_addr >> 6) & 0xFFFFFFFFu);
}

static void video_pipeline_arm_downstream(uint16_t w, uint16_t h, uintptr_t fb0, uintptr_t fb1)
{
    /* 1. Image Enhancement (0x60004000): unity pass-through */
    *reg32(IMX219_IMG_ENH_BASE, 0x04u) = 0x02u; /* Reset */
    delay_ms(2u);
    *reg32(IMX219_IMG_ENH_BASE, 0x08u) = 128u;  /* R_CONSTANT */
    *reg32(IMX219_IMG_ENH_BASE, 0x0Cu) = 128u;  /* G_CONSTANT */
    *reg32(IMX219_IMG_ENH_BASE, 0x10u) = 128u;  /* B_CONSTANT */
    *reg32(IMX219_IMG_ENH_BASE, 0x14u) = 0u;    /* SECOND_CONSTANT */
    *reg32(IMX219_IMG_ENH_BASE, 0x04u) = 0x01u; /* Enable */

    /* 2. Image Scalar (0x60005000): 1:1 pass-through (w x h -> w x h) */
    *reg32(IMX219_IMG_SCAL_BASE, 0x04u) = 0x02u; /* Reset */
    delay_ms(2u);
    *reg32(IMX219_IMG_SCAL_BASE, 0x08u) = w;     /* INPUT_HRES */
    *reg32(IMX219_IMG_SCAL_BASE, 0x0Cu) = h;     /* INPUT_VRES */
    *reg32(IMX219_IMG_SCAL_BASE, 0x10u) = w;     /* OUTPUT_HRES */
    *reg32(IMX219_IMG_SCAL_BASE, 0x14u) = h;     /* OUTPUT_VRES */
    *reg32(IMX219_IMG_SCAL_BASE, 0x18u) = (uint32_t)(((uint32_t)(w - 1u) * 1024u) / w);
    *reg32(IMX219_IMG_SCAL_BASE, 0x1Cu) = (uint32_t)(((uint32_t)(h - 1u) * 1024u) / h);
    *reg32(IMX219_IMG_SCAL_BASE, 0x04u) = 0x01u; /* Enable */

    /* 3. VDMA Write (0x60000000): flush, enable IRQs, pre-queue 2 DDR slots */
    *reg32(s_vdma_wr_base, VDMA_OFF_CTRL_REG) = 0x02u;
    delay_ms(2u);
    *reg32(s_vdma_wr_base, VDMA_OFF_ISR)      = 0x1Fu;
    *reg32(s_vdma_wr_base, VDMA_OFF_IEN)      = 0x1Fu;
    *reg32(s_vdma_wr_base, VDMA_OFF_GIE)      = 0x01u;
    vdma_queue_addr(fb0);
    vdma_queue_addr(fb1);
    *reg32(s_vdma_wr_base, VDMA_OFF_CTRL_REG) = 0x01u;
}

static int imx219_write_reg16_be(uint16_t reg, uint16_t val)
{
    if (IMX219_WriteReg16(reg, (uint8_t)(val >> 8)) != 0) return -1;
    if (IMX219_WriteReg16((uint16_t)(reg + 1u), (uint8_t)(val & 0xFFu)) != 0) return -2;
    return 0;
}

static int imx219_start_dphy_test(const imx219_dphy_test_t *d)
{
    if (IMX219_WriteReg16(0x0103u, 0x01u) != 0) return -1; /* SW reset */
    delay_ms(10u);

    for (size_t i = 0u; i < (sizeof(s_imx219_common) / sizeof(s_imx219_common[0])); i++) {
        if (IMX219_WriteReg16(s_imx219_common[i].reg, s_imx219_common[i].val) != 0) {
            return -(int)(i + 2u);
        }
    }

    /* 1280x720 unbinned window with long ~80 ms active HS-clock window */
    if (imx219_write_reg16_be(0x0160u, IMX219_TEST_FRM_LEN)  != 0) return -100;
    if (imx219_write_reg16_be(0x0162u, IMX219_TEST_LINE_LEN) != 0) return -101;
    if (imx219_write_reg16_be(0x015Au, IMX219_TEST_COARSE)   != 0) return -102;
    if (imx219_write_reg16_be(0x0164u, 1000u)                != 0) return -103; /* X_ADD_STA */
    if (imx219_write_reg16_be(0x0166u, 2279u)                != 0) return -104; /* X_ADD_END */
    if (imx219_write_reg16_be(0x0168u,  872u)                != 0) return -105; /* Y_ADD_STA */
    if (imx219_write_reg16_be(0x016Au, 1591u)                != 0) return -106; /* Y_ADD_END */
    if (imx219_write_reg16_be(0x016Cu, IMX219_TEST_W)        != 0) return -107; /* X_OUT */
    if (imx219_write_reg16_be(0x016Eu, IMX219_TEST_H)        != 0) return -108; /* Y_OUT */

    /* PLL & output pixel format */
    if (IMX219_WriteReg16(0x0307u, d->vt_mpy) != 0) return -109;
    if (IMX219_WriteReg16(0x0309u, d->op_div) != 0) return -110;
    if (IMX219_WriteReg16(0x030Du, d->op_mpy) != 0) return -111;
    if (IMX219_WriteReg16(0x018Cu, d->fmt)    != 0) return -112;
    if (IMX219_WriteReg16(0x018Du, d->fmt)    != 0) return -113;

    /* Program manual D-PHY timings before leaving standby */
    if (d->dphy_manual != 0u) {
        if (imx219_write_reg16_be(0x0118u, d->tclk_post)  != 0) return -114;
        if (imx219_write_reg16_be(0x011Au, d->ths_prep)   != 0) return -115;
        if (imx219_write_reg16_be(0x011Cu, d->ths_zero)   != 0) return -116;
        if (imx219_write_reg16_be(0x011Eu, d->ths_trail)  != 0) return -117;
        if (imx219_write_reg16_be(0x0120u, d->tclk_trail) != 0) return -118;
        if (imx219_write_reg16_be(0x0122u, d->tclk_prep)  != 0) return -119;
        if (imx219_write_reg16_be(0x0124u, d->tclk_zero)  != 0) return -120;
        if (imx219_write_reg16_be(0x0126u, d->tlpx)       != 0) return -121;
        if (IMX219_WriteReg16(0x0128u, 0x01u)             != 0) return -122; /* Manual D-PHY */
    } else {
        if (IMX219_WriteReg16(0x0128u, 0x00u)             != 0) return -123; /* Auto D-PHY */
    }

    /* Arm downstream ISP + VDMA and keep CSI2RX enabled WITHOUT pulsing 0x02 reset */
    video_pipeline_arm_downstream(IMX219_TEST_W, IMX219_TEST_H, s_slots[0], s_slots[1]);
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x01u;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR)      = 0xFFu;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_IER)      = 0xFFu;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_GIE)      = 0x01u;

    /* Release IMX219 from LP-11 standby into streaming */
    if (IMX219_WriteReg16(0x0100u, 0x01u) != 0) return -124;
    return 0;
}

int IMX219_ReadReg16(uint16_t reg, uint8_t *val)
{
    uint8_t tx[2] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFFu) };
    uint32_t guard = 1000000u;

    s_i2c_status = MSS_I2C_IN_PROGRESS;
    MSS_I2C_write_read(IMX219_I2C_INSTANCE, IMX219_I2C_ADDR, tx, sizeof(tx),
                       val, 1u, MSS_I2C_RELEASE_BUS);
    while ((s_i2c_status == MSS_I2C_IN_PROGRESS) && (--guard > 0u)) { }
    return (s_i2c_status == MSS_I2C_SUCCESS) ? 0 : -1;
}

int IMX219_WriteReg16(uint16_t reg, uint8_t val)
{
    uint8_t tx[3] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFFu), val };
    uint32_t guard = 1000000u;

    s_i2c_status = MSS_I2C_IN_PROGRESS;
    MSS_I2C_write(IMX219_I2C_INSTANCE, IMX219_I2C_ADDR, tx, sizeof(tx),
                  MSS_I2C_RELEASE_BUS);
    while ((s_i2c_status == MSS_I2C_IN_PROGRESS) && (--guard > 0u)) { }
    return (s_i2c_status == MSS_I2C_SUCCESS) ? 0 : -1;
}

int IMX219_ProbeId(uint16_t *chip_id)
{
    uint8_t hi = 0u, lo = 0u;
    if (IMX219_ReadReg16(0x0000u, &hi) != 0) return -1;
    if (IMX219_ReadReg16(0x0001u, &lo) != 0) return -2;
    *chip_id = (uint16_t)(((uint16_t)hi << 8) | lo);
    return 0;
}

int IMX219_Init(mss_uart_instance_t *log_uart, uint16_t width, uint16_t height)
{
    uint16_t id = 0u;
    char line[220];

    (void)width;
    (void)height;

    s_log_uart = log_uart;
    s_width = IMX219_TEST_W;
    s_height = IMX219_TEST_H;
    s_vdma_wr_base = 0x60000000u;

    MSS_I2C_init(IMX219_I2C_INSTANCE, IMX219_I2C_SELF_ADDR, MSS_I2C_PCLK_DIV_192);
    MSS_I2C_register_transfer_completion_handler(IMX219_I2C_INSTANCE, IMX219_i2c_handler);

    PLIC_SetPriority(I2C1_MAIN_PLIC, 2);
    PLIC_EnableIRQ(I2C1_MAIN_PLIC);

    if (IMX219_ProbeId(&id) != 0) {
        snprintf(line, sizeof(line), "[IMX219] I2C probe err=%d\r\n", (int)s_i2c_status);
        IMX219_log(line);
        return -1;
    }
    snprintf(line, sizeof(line), "[IMX219] chip ID = 0x%04X\r\n", id);
    IMX219_log(line);

    /* One-time check: verify whether 0x6000105C (MIPI_CAM_DATA_TYPE) is RO or RW */
    uint32_t dt_before = *reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE);
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE) = 0x2Bu;
    uint32_t dt_after  = *reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE);
    snprintf(line, sizeof(line), "[CSI2 DT WR] before=0x%X after=0x%X\r\n",
             (unsigned)dt_before, (unsigned)dt_after);
    IMX219_log(line);

    /* Reset CSI2RX once while sensor is in standby, then leave it un-reset across tests */
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x02u;
    delay_ms(5u);
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x01u;

    size_t active_idx = 0u;
    for (size_t i = 0u; i < (sizeof(s_dphy_tests) / sizeof(s_dphy_tests[0])); i++) {
        int rc = imx219_start_dphy_test(&s_dphy_tests[i]);
        uint32_t clk_hits = 0u, csi_isr_acc = 0u, vd_isr_acc = 0u;

        for (uint32_t s = 0u; s < 120u; s++) {
            if (*reg32(IMX219_CSI2_BASE, CSI2_OFF_CLK_STATUS) != 0u) clk_hits++;
            csi_isr_acc |= *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR);
            vd_isr_acc  |= *reg32(s_vdma_wr_base, VDMA_OFF_ISR);
            delay_ms(2u);
        }

        uint32_t wc    = *reg32(IMX219_CSI2_BASE, CSI2_OFF_WORD_COUNT);
        uint32_t dt    = *reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE);
        uint32_t res   = *reg32(IMX219_CSI2_BASE, CSI2_OFF_FRAME_RES);
        uint32_t avg   = *reg32(IMX219_IMG_ENH_BASE, 0x18u);
        uint32_t bytes = *reg32(s_vdma_wr_base, VDMA_OFF_FRAME_SIZE_FIFO);

        snprintf(line, sizeof(line),
                 "[%-14s] rc=%d clk=%u/120 csi=0x%02X wc=0x%X dt=0x%X res=0x%X avg=0x%X vd=0x%02X bytes=%u\r\n",
                 s_dphy_tests[i].name, rc, (unsigned)clk_hits, (unsigned)csi_isr_acc,
                 (unsigned)wc, (unsigned)dt, (unsigned)res, (unsigned)avg,
                 (unsigned)vd_isr_acc, (unsigned)bytes);
        IMX219_log(line);

        if ((bytes > 0u) || (dt != 0u) || (csi_isr_acc != 0u) || (avg != 0u)) {
            active_idx = i;
            break;
        }
    }

    int rc = imx219_start_dphy_test(&s_dphy_tests[active_idx]);

    /* Confirm manual D-PHY registers latched on the active profile */
    IMX219_log("[DPHY 0118..0129]");
    for (uint16_t r = 0x0118u; r <= 0x0129u; r++) {
        uint8_t v = 0u;
        (void)IMX219_ReadReg16(r, &v);
        snprintf(line, sizeof(line), " %02X", v);
        IMX219_log(line);
    }
    IMX219_log("\r\n");

    /* 1. Full CSI2RX register dump (confirm CTRL=1, GIE=1, IER=0xFF latched) */
    IMX219_log("[CSI2 DUMP]\r\n");
    for (uint32_t off = 0x00u; off <= 0x60u; off += 4u) {
        snprintf(line, sizeof(line), "  +0x%02X = 0x%08X\r\n",
                 (unsigned)off, (unsigned)*reg32(IMX219_CSI2_BASE, off));
        IMX219_log(line);
    }

    /* 2. Verify 1-lane auto D-PHY with standard LINE_LENGTH_A=3448 and tight no-delay poll */
    (void)IMX219_WriteReg16(0x0100u, 0x00u); /* SW standby */
    delay_ms(10u);
    (void)IMX219_WriteReg16(0x0114u, 0x00u); /* 1-lane -> expects lane-mismatch IRQ */
    (void)IMX219_WriteReg16(0x0128u, 0x00u); /* Auto D-PHY */
    (void)IMX219_WriteReg16(0x018Cu, 0x0Au); /* RAW10 */
    (void)IMX219_WriteReg16(0x018Du, 0x0Au);
    (void)IMX219_WriteReg16(0x0309u, 0x0Au); /* OPPXCK_DIV = 10 */
    (void)imx219_write_reg16_be(0x0162u, 3448u);
    (void)imx219_write_reg16_be(0x0160u, IMX219_TEST_FRM_LEN); /* 760 >= Y_OUT(720) */
    (void)imx219_write_reg16_be(0x015Au, IMX219_TEST_COARSE);  /* 700 */

    uint8_t r0114 = 0xEEu, r0128 = 0xEEu, r018c = 0xEEu, r0309 = 0xEEu;
    (void)IMX219_ReadReg16(0x0114u, &r0114);
    (void)IMX219_ReadReg16(0x0128u, &r0128);
    (void)IMX219_ReadReg16(0x018Cu, &r018c);
    (void)IMX219_ReadReg16(0x0309u, &r0309);

    *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR) = 0xFFu;
    (void)IMX219_WriteReg16(0x0100u, 0x01u); /* STREAM ON */

    uint32_t isr_acc = 0u, wc_acc = 0u, dt_acc = 0u;
    uint32_t clk_hi = 0u, clk_lo = 0u, saw_lock = 0u, prev_clk = 0u, drops = 0u;
    uint32_t plic_acc[6] = { 0u };

    for (uint32_t s = 0u; s < 3000000u; s++) {
        uint32_t c = (*reg32(IMX219_CSI2_BASE, CSI2_OFF_CLK_STATUS) != 0u) ? 1u : 0u;
        if (c != 0u) {
            clk_hi++;
            saw_lock = 1u;
        } else {
            clk_lo++;
        }
        if (saw_lock && prev_clk && !c) {
            drops++;
        }
        prev_clk = c;

        isr_acc |= *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR);
        wc_acc  |= *reg32(IMX219_CSI2_BASE, CSI2_OFF_WORD_COUNT);
        dt_acc  |= *reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE);

        if ((s & 0x3FFu) == 0u) {
            for (uint32_t w = 0u; w < 6u; w++) {
                plic_acc[w] |= *(volatile uint32_t *)(PIC64GX_PLIC_PEND_BASE + (w * 4u));
            }
        }
    }

    snprintf(line, sizeof(line),
             "[1L_TIGHT] reg=%02X/%02X/%02X/%02X clk=%u/%u drops=%u isr=0x%02X wc=0x%X dt=0x%X\r\n",
             r0114, r0128, r018c, r0309,
             (unsigned)clk_hi, (unsigned)clk_lo, (unsigned)drops,
             (unsigned)isr_acc, (unsigned)wc_acc, (unsigned)dt_acc);
    IMX219_log(line);
    /* Snapshot PLIC pending BEFORE touching camera/pipeline */
    uint32_t plic_pre[6];
    for (uint32_t w = 0u; w < 6u; w++) {
        plic_pre[w] = *(volatile uint32_t *)(PIC64GX_PLIC_PEND_BASE + (w * 4u));
    }
    snprintf(line, sizeof(line), "[PLIC PRE ] %08X %08X %08X %08X %08X %08X\r\n",
             (unsigned)plic_pre[0], (unsigned)plic_pre[1], (unsigned)plic_pre[2],
             (unsigned)plic_pre[3], (unsigned)plic_pre[4], (unsigned)plic_pre[5]);
    IMX219_log(line);

    snprintf(line, sizeof(line),
             "[PLIC PEND] %08X %08X %08X %08X %08X %08X\r\n",
             (unsigned)plic_acc[0], (unsigned)plic_acc[1], (unsigned)plic_acc[2],
             (unsigned)plic_acc[3], (unsigned)plic_acc[4], (unsigned)plic_acc[5]);
    IMX219_log(line);
        /* Check if any new PLIC bit appeared vs baseline, plus VDMA ISR */
    uint32_t plic_now[6];
    for (uint32_t w = 0u; w < 6u; w++) {
        plic_now[w] = *(volatile uint32_t *)(PIC64GX_PLIC_PEND_BASE + (w * 4u));
    }
    snprintf(line, sizeof(line), "[PLIC DIFF] %08X %08X %08X %08X %08X %08X vd=0x%02X\r\n",
             (unsigned)(plic_now[0] ^ plic_pre[0]), (unsigned)(plic_now[1] ^ plic_pre[1]),
             (unsigned)(plic_now[2] ^ plic_pre[2]), (unsigned)(plic_now[3] ^ plic_pre[3]),
             (unsigned)(plic_now[4] ^ plic_pre[4]), (unsigned)(plic_now[5] ^ plic_pre[5]),
             (unsigned)*reg32(s_vdma_wr_base, VDMA_OFF_ISR));
    IMX219_log(line);

    /* Quick 256 Mbps/lane RAW10 2-lane check (24/3 * 32 = 256M) with auto D-PHY */
    (void)IMX219_WriteReg16(0x0100u, 0x00u);
    delay_ms(5u);
    (void)IMX219_WriteReg16(0x0114u, 0x01u); /* 2-lane */
    (void)IMX219_WriteReg16(0x0128u, 0x00u); /* Auto D-PHY */
    (void)IMX219_WriteReg16(0x0307u, 32u);
    (void)IMX219_WriteReg16(0x030Du, 32u);
    (void)IMX219_WriteReg16(0x0100u, 0x01u);
    delay_ms(50u);
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x02u; /* reset mid-stream */
    delay_ms(1u);
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x01u;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR)      = 0xFFu;
    uint32_t isr256 = 0u, clk256 = 0u;
    for (uint32_t s = 0u; s < 200u; s++) {
        if (*reg32(IMX219_CSI2_BASE, CSI2_OFF_CLK_STATUS) != 0u) clk256++;
        isr256 |= *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR);
        delay_ms(2u);
    }
    snprintf(line, sizeof(line), "[256M_2L  ] clk=%u/200 isr=0x%02X wc=0x%X dt=0x%X\r\n",
             (unsigned)clk256, (unsigned)isr256,
             (unsigned)*reg32(IMX219_CSI2_BASE, CSI2_OFF_WORD_COUNT),
             (unsigned)*reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE));
    IMX219_log(line);


    return rc;
}

int IMX219_CaptureStill(IMX219_frame_t *out_frame, uint32_t poll_timeout)
{
    char line[220];
    uint32_t guard = poll_timeout;

    if (out_frame == NULL) return -1;

    /* Poison first 8 bytes so we can verify VDMA overwrote DDR */
    volatile uint8_t *p = (volatile uint8_t *)s_slots[0];
    for (size_t i = 0u; i < 8u; i++) {
        p[i] = 0xAAu;
    }

    *reg32(s_vdma_wr_base, VDMA_OFF_CTRL_REG) = 0x02u; /* Reset + flush FIFOs */
    delay_ms(2u);
    *reg32(s_vdma_wr_base, VDMA_OFF_ISR)      = 0x1Fu; /* W1C */
    *reg32(s_vdma_wr_base, VDMA_OFF_IEN)      = 0x01u; /* Enable EOF */
    *reg32(s_vdma_wr_base, VDMA_OFF_GIE)      = 0x01u;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR)    = 0xFFu;

    vdma_queue_addr(s_slots[0]);
    *reg32(s_vdma_wr_base, VDMA_OFF_CTRL_REG)   = 0x01u;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x01u;

    while (((*reg32(s_vdma_wr_base, VDMA_OFF_ISR) & 0x01u) == 0u) && (--guard > 0u)) { }

    IMX219_diag_t d;
    IMX219_GetDiag(&d);
    snprintf(line, sizeof(line),
             "[CAP] clk=0x%X csi_isr=0x%X dt=0x%X res=0x%X vd_isr=0x%X bytes=%u avg=0x%08X ddr=%02X %02X %02X %02X %02X %02X\r\n",
             (unsigned)d.csi_clk_status, (unsigned)d.csi_isr,
             (unsigned)d.csi_data_type, (unsigned)d.csi_frame_res,
             (unsigned)d.vdma_isr, (unsigned)d.vdma_frame_bytes,
             (unsigned)*reg32(IMX219_IMG_ENH_BASE, 0x18u),
             p[0], p[1], p[2], p[3], p[4], p[5]);
    IMX219_log(line);

    if ((d.vdma_isr & 0x01u) == 0u || d.vdma_frame_bytes == 0u) {
        *reg32(s_vdma_wr_base, VDMA_OFF_ISR) = 0x1Fu;
        return -2;
    }

    *reg32(s_vdma_wr_base, VDMA_OFF_ISR) = 0x01u;
    out_frame->phys_addr = s_slots[0];
    out_frame->bytes     = d.vdma_frame_bytes;
    out_frame->width     = s_width;
    out_frame->height    = s_height;
    out_frame->ready     = 1u;
    return 0;
}

void IMX219_StreamStart(uint8_t lanes, uint8_t data_type)
{
    (void)lanes;
    (void)data_type;

    *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR) = 0xFFu;
    *reg32(s_vdma_wr_base, VDMA_OFF_ISR)   = 0x1Fu;

    s_write_slot = 0u;
    vdma_queue_addr(s_slots[0]);
    vdma_queue_addr(s_slots[1]);

    *reg32(s_vdma_wr_base, VDMA_OFF_IEN)        = 0x01u;
    *reg32(s_vdma_wr_base, VDMA_OFF_GIE)        = 0x01u;
    *reg32(s_vdma_wr_base, VDMA_OFF_CTRL_REG)   = 0x01u;
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x01u;
    s_streaming = 1u;
}

void IMX219_StreamStop(void)
{
    *reg32(IMX219_CSI2_BASE, CSI2_OFF_CTRL_REG) = 0x00u;
    *reg32(s_vdma_wr_base, VDMA_OFF_CTRL_REG)   = 0x00u;
    s_streaming = 0u;
}

int IMX219_StreamPollFrame(IMX219_frame_t *out_frame)
{
    if (!s_streaming || out_frame == NULL) return 0;

    if ((*reg32(s_vdma_wr_base, VDMA_OFF_ISR) & 0x01u) == 0u) {
        return 0;
    }

    uint32_t completed_slot = s_write_slot;
    uint32_t bytes = *reg32(s_vdma_wr_base, VDMA_OFF_FRAME_SIZE_FIFO);
    *reg32(s_vdma_wr_base, VDMA_OFF_ISR) = 0x01u;

    s_write_slot ^= 1u;
    vdma_queue_addr(s_slots[s_write_slot]);

    if (bytes == 0u) return -1;

    out_frame->phys_addr = s_slots[completed_slot];
    out_frame->bytes     = bytes;
    out_frame->width     = s_width;
    out_frame->height    = s_height;
    out_frame->ready     = 1u;
    return 1;
}

void IMX219_Rgb888ToRgb565Scaled(const uint8_t *src, uint16_t src_w, uint16_t src_h,
                                 uint16_t *dst, uint16_t dst_w, uint16_t dst_h)
{
    for (uint16_t y = 0u; y < dst_h; y++) {
        uint16_t sy = (uint16_t)((uint32_t)y * src_h / dst_h);
        for (uint16_t x = 0u; x < dst_w; x++) {
            uint16_t sx = (uint16_t)((uint32_t)x * src_w / dst_w);
            size_t idx = ((size_t)sy * src_w + sx) * 3u;
            uint8_t r = src[idx + 0u];
            uint8_t g = src[idx + 1u];
            uint8_t b = src[idx + 2u];
            dst[(size_t)y * dst_w + x] =
                (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
        }
    }
}

void IMX219_GetDiag(IMX219_diag_t *diag)
{
    if (diag == NULL) return;
    diag->csi_clk_status   = *reg32(IMX219_CSI2_BASE, CSI2_OFF_CLK_STATUS);
    diag->csi_isr          = *reg32(IMX219_CSI2_BASE, CSI2_OFF_ISR);
    diag->csi_frame_res    = *reg32(IMX219_CSI2_BASE, CSI2_OFF_FRAME_RES);
    diag->csi_data_type    = *reg32(IMX219_CSI2_BASE, CSI2_OFF_DATA_TYPE);
    diag->vdma_isr         = *reg32(s_vdma_wr_base, VDMA_OFF_ISR);
    diag->vdma_frame_bytes = *reg32(s_vdma_wr_base, VDMA_OFF_FRAME_SIZE_FIFO);
}
