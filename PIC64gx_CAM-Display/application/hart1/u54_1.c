/******************************************************************************
 * Copyright 2019 Microchip FPGA Embedded Systems Solutions.
 *
 * SPDX-License-Identifier: MIT
 *
 * @file u54_1.c
 *
 * @brief Application code running on U54_1 (SPI1 ILI9488 + IMX219 still capture).
 */

#include <stdio.h>
#include <string.h>
#include "pic64gx_hal/mss_hal.h"
#include "drivers/mss/mss_spi/mss_spi.h"
#include "drivers/mss/mss_mmuart/mss_uart.h"
#include "drivers/mss/mss_gpio/mss_gpio.h"
#include "middleware/ili9488/ILI9488.h"
#include "drivers/mss/mss_i2c/mss_i2c.h"
#include "middleware/mXT336U/mXT336U.h"
#include "mss_timer/mss_timer.h"
#include "middleware/IMX219/imx219.h"

#define I2C_MASTER &g_mss_i2c0_lo
#define MASTER_SER_ADDR 0x21u

#define CAM_SRC_W 1280u
#define CAM_SRC_H 720u
#define CAM_DSP_W 480u
#define CAM_DSP_H 320u
#define CAM_POLL_TIMEOUT 10000000u

/* 0 = YUYV ([Y0, U, Y1, V]), 1 = UYVY ([U, Y0, V, Y1]) */
#define CAM_YUV422_UYVY 0u

extern void delay_ms(uint32_t ms);

static void mss_spi_overflow_handler(uint8_t mss_spi_core);

static uint8_t s_line_rgb888[CAM_DSP_W * 3u] __attribute__((aligned(64)));

void i2c0_completion_handler(mss_i2c_instance_t *instance, mss_i2c_status_t status)
{
    (void)instance;
    if (status != MSS_I2C_SUCCESS)
    {
        ASSERT(0);
    }
}

static inline uint8_t clamp_u8(int32_t v)
{
    if (v < 0)
        return 0u;
    if (v > 255)
        return 255u;
    return (uint8_t)v;
}

/*
 * Decodes a captured YUV422 frame in DDR (2 bytes/pixel, DS50003724B §6.15.1)
 * and blits it scaled to 480x320 RGB888 on the ILI9488.
 */
static int Display_ShowStillImage_YUV422(const IMX219_frame_t *frame)
{
    if ((frame == NULL) || (frame->ready == 0u) || (frame->phys_addr == 0u))
    {
        return -1;
    }

    const uint16_t src_w = (frame->width != 0u) ? frame->width : CAM_SRC_W;
    const uint16_t src_h = (frame->height != 0u) ? frame->height : CAM_SRC_H;
    const uint8_t *src = (const uint8_t *)frame->phys_addr;

    setRotation(1);

    for (uint16_t y = 0u; y < CAM_DSP_H; y++)
    {
        const uint16_t sy = (uint16_t)(((uint32_t)y * src_h) / CAM_DSP_H);
        const uint8_t *src_row = src + ((size_t)sy * src_w * 2u);

        for (uint16_t x = 0u; x < CAM_DSP_W; x++)
        {
            const uint16_t sx = (uint16_t)(((uint32_t)x * src_w) / CAM_DSP_W);
            const size_t pair_base = (size_t)(sx & ~1u) * 2u;

#if (CAM_YUV422_UYVY == 0u)
            const int32_t yv = (int32_t)src_row[pair_base + ((sx & 1u) ? 2u : 0u)];
            const int32_t u = (int32_t)src_row[pair_base + 1u] - 128;
            const int32_t v = (int32_t)src_row[pair_base + 3u] - 128;
#else
            const int32_t u = (int32_t)src_row[pair_base + 0u] - 128;
            const int32_t yv = (int32_t)src_row[pair_base + ((sx & 1u) ? 3u : 1u)];
            const int32_t v = (int32_t)src_row[pair_base + 2u] - 128;
#endif
            int32_t c = yv - 16;
            if (c < 0)
                c = 0;

            const size_t d_idx = (size_t)x * 3u;
            s_line_rgb888[d_idx + 0u] = clamp_u8((298 * c + 409 * v + 128) >> 8);
            s_line_rgb888[d_idx + 1u] = clamp_u8((298 * c - 100 * u - 208 * v + 128) >> 8);
            s_line_rgb888[d_idx + 2u] = clamp_u8((298 * c + 516 * u + 128) >> 8);
        }

        FlushRGB888(0u, y, (uint16_t)(CAM_DSP_W - 1u), y, s_line_rgb888);
    }

    return 0;
}

static const uint8_t g_message2[] =
    "\r\n\r\n\r\n **** PIC64GX camera still capture example ****\r\n\r\n\r\n";

void u54_1(void)
{
#if (IMAGE_LOADED_BY_BOOTLOADER == 0)
    clear_soft_interrupt();
    set_csr(mie, MIP_MSIP);

    do
    {
        __asm("wfi");
    } while (0 == (read_csr(mip) & MIP_MSIP));

    clear_soft_interrupt();
#endif

    (void)mss_config_clk_rst(MSS_PERIPH_SPI1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_MMUART1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO2, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO0, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_I2C0, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_I2C1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_TIMER, (uint8_t)1, PERIPHERAL_ON);

    uint8_t r_fic0 = mss_config_clk_rst(MSS_PERIPH_FIC0, (uint8_t)1, PERIPHERAL_ON);
    uint8_t r_fic2 = mss_config_clk_rst(MSS_PERIPH_FIC2, (uint8_t)1, PERIPHERAL_ON);
    uint8_t r_fic3 = mss_config_clk_rst(MSS_PERIPH_FIC3, (uint8_t)1, PERIPHERAL_ON);

    /* Initialize MMUART1 BEFORE calling MSS_UART_polled_tx_string() */
    MSS_UART_init(&g_mss_uart1_lo, MSS_UART_115200_BAUD,
                  MSS_UART_DATA_8_BITS | MSS_UART_NO_PARITY | MSS_UART_ONE_STOP_BIT);
    MSS_UART_polled_tx_string(&g_mss_uart1_lo, g_message2);

    char sys_log[160];
    snprintf(sys_log, sizeof(sys_log),
             "[FIC] rc=%u/%u/%u SUBBLK_CLK=0x%08X SOFT_RST=0x%08X\r\n",
             r_fic0, r_fic2, r_fic3,
             (unsigned)SYSREG->SUBBLK_CLOCK_CR,
             (unsigned)SYSREG->SOFT_RESET_CR);
    MSS_UART_polled_tx_string(&g_mss_uart1_lo, (const uint8_t *)sys_log);

    const uintptr_t bases[] = {0x60002000u, 0x60003000u, 0x60006000u};
    for (size_t i = 0u; i < 3u; i++)
    {
        snprintf(sys_log, sizeof(sys_log), "[PIPE 0x%08X] +00=0x%08X +04=0x%08X\r\n",
                 (unsigned)bases[i],
                 (unsigned)*(volatile uint32_t *)(bases[i] + 0x00u),
                 (unsigned)*(volatile uint32_t *)(bases[i] + 0x04u));
        MSS_UART_polled_tx_string(&g_mss_uart1_lo, (const uint8_t *)sys_log);
    }

    MSS_SPI_init(&g_mss_spi1_lo);
    MSS_TIM1_init(TIMER_LO, MSS_TIMER_ONE_SHOT_MODE);
    MSS_SPI_configure_master_mode(&g_mss_spi1_lo, MSS_SPI_SLAVE_0, MSS_SPI_MODE0,
                                  8u, MSS_SPI_BLOCK_TRANSFER_FRAME_SIZE,
                                  mss_spi_overflow_handler);

    MSS_GPIO_init(GPIO0_LO);
    MSS_GPIO_init(GPIO1_LO);
    MSS_GPIO_init(GPIO2_LO);

    PLIC_init();
    PLIC_SetPriority(I2C0_MAIN_PLIC, 2);
    PLIC_SetPriority(I2C0_ALERT_PLIC, 2);
    PLIC_SetPriority(I2C0_SUS_PLIC, 2);

    __enable_irq();

    PLIC_EnableIRQ(I2C0_MAIN_PLIC);
    PLIC_EnableIRQ(I2C0_ALERT_PLIC);
    PLIC_EnableIRQ(I2C0_SUS_PLIC);

    MSS_GPIO_config(GPIO1_LO, 1, MSS_GPIO_OUTPUT_MODE);
    MSS_GPIO_config(GPIO1_LO, 2, MSS_GPIO_OUTPUT_MODE);
    MSS_GPIO_config(GPIO1_LO, 3, MSS_GPIO_OUTPUT_MODE);
    MSS_GPIO_config(GPIO2_LO, 21, MSS_GPIO_INPUT_MODE);
    MSS_GPIO_config(GPIO2_LO, 20, MSS_GPIO_OUTPUT_MODE);
    MSS_GPIO_config(GPIO0_LO, 0, MSS_GPIO_OUTPUT_MODE); /* MIPI CAM ENABLE */

    MSS_I2C_init(I2C_MASTER, MASTER_SER_ADDR, MSS_I2C_PCLK_DIV_192);
    MSS_I2C_register_transfer_completion_handler(I2C_MASTER, i2c0_completion_handler);

    // ILI9488_Init();

    /* Pulse IMX219 enable pin */
    MSS_GPIO_set_output(GPIO0_LO, 0, 0u);
    delay_ms(20u);
    MSS_GPIO_set_output(GPIO0_LO, 0, 1u);
    delay_ms(20u);

    // mXT336U_Init();
    setRotation(1);
    ILI9341_Fill_Screen(BLUE); /* Confirms SPI1 + ILI9488 are alive */

    IMX219_frame_t frame = {0};
    if (IMX219_Init(&g_mss_uart1_lo, CAM_SRC_W, CAM_SRC_H) == 0)
    {
        if (IMX219_CaptureStill(&frame, CAM_POLL_TIMEOUT) == 0)
        {
            (void)Display_ShowStillImage_YUV422(&frame);
        }
        else
        {
            ILI9341_Fill_Screen(RED); /* Capture failed / timed out */
        }
    }

    uint16_t touchx = 0u, touchy = 0u;
    while (1)
    {
        touchx = getX();
        touchy = getY();

        /* Tap screen to capture and refresh still image */
        if ((touchx > 0u) || (touchy > 0u))
        {
            if (IMX219_CaptureStill(&frame, CAM_POLL_TIMEOUT) == 0)
            {
                (void)Display_ShowStillImage_YUV422(&frame);
            }
            delay_ms(300u);
        }
    }
}

static void mss_spi_overflow_handler(uint8_t mss_spi_core)
{
    if (mss_spi_core)
    {
        (void)mss_config_clk_rst(MSS_PERIPH_SPI1, (uint8_t)1, PERIPHERAL_OFF);
        (void)mss_config_clk_rst(MSS_PERIPH_SPI1, (uint8_t)1, PERIPHERAL_ON);
    }
    else
    {
        (void)mss_config_clk_rst(MSS_PERIPH_SPI0, (uint8_t)1, PERIPHERAL_OFF);
        (void)mss_config_clk_rst(MSS_PERIPH_SPI0, (uint8_t)1, PERIPHERAL_ON);
    }
}
