// /******************************************************************************
//  *
//  * SPDX-License-Identifier: MIT
//  *
//  * @file u54_1.c
//  *
//  * @author Abhishek
//  *
//  * @brief Application code running on U54_1.
//  *
//  * Example project demonstrate the lvgl graphics library with ILI9488 display controller
//  * in PIC64GX
//  *
//  */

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

#include "middleware/lvgl/lvgl.h"
#include "middleware/lvgl/demos/widgets/lv_demo_widgets.h"

#define DISP_HOR_RES        480
#define DISP_VER_RES        320
#define DRAW_BUF_LINES      320
#define BYTES_PER_PIXEL     3U   /* LV_COLOR_FORMAT_RGB888 for FlushRGB888 */

static uint8_t __attribute__((aligned(4))) s_draw_buf1[DISP_HOR_RES * DRAW_BUF_LINES * BYTES_PER_PIXEL];


#define I2C_MASTER      &g_mss_i2c0_lo
#define MASTER_SER_ADDR 0x21

extern void delay_ms(uint32_t ms);
static void mss_spi_overflow_handler(uint8_t mss_spi_core);

void i2c0_completion_handler(mss_i2c_instance_t *instance, mss_i2c_status_t status)
{
    if (status != MSS_I2C_SUCCESS)
    {
        ASSERT(0);
    }
}

/*------------------------------------------------------------------------------
 * LVGL v9 Display Flush Callback
 */
static void my_disp_flush(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    FlushRGB888((uint16_t)area->x1, (uint16_t)area->y1,
                        (uint16_t)area->x2, (uint16_t)area->y2,
                        px_map);

    lv_display_flush_ready(disp);
}

/*------------------------------------------------------------------------------
 * LVGL v9 Touchscreen Read Callback (mXT336U)
 */
static void my_touchpad_read(lv_indev_t * indev, lv_indev_data_t * data)
{
    (void)indev;

    uint16_t touchx = getX();
    uint16_t touchy = getY();

    /*
     * Note: Check your mXT336U.h for a dedicated touch-detect function, or check
     * the CHG/INT pin (GPIO2_LO pin 21, configured as input in your design).
     * If getX()/getY() return 0 when untouched, this check works directly:
     */
    if (touchx > 0 && touchy > 0 && touchx < DISP_HOR_RES && touchy < DISP_VER_RES)
    {
        data->point.x = (int32_t)touchx;
        data->point.y = (int32_t)touchy;
        data->state   = LV_INDEV_STATE_PRESSED;
    }
    else
    {
        data->state   = LV_INDEV_STATE_RELEASED;
    }
}

uint8_t g_message2[] = "\r\n\r\n **** PIC64GX LVGL Demo ****\r\n\r\n";

void u54_1(void)
{
#if (IMAGE_LOADED_BY_BOOTLOADER == 0)
    clear_soft_interrupt();
    set_csr(mie, MIP_MSIP);
    do {
        __asm("wfi");
    } while (0 == (read_csr(mip) & MIP_MSIP));
    clear_soft_interrupt();
#endif

    (void)mss_config_clk_rst(MSS_PERIPH_SPI1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_MMUART1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO2, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_I2C0, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_TIMER, (uint8_t)1, PERIPHERAL_ON);

    MSS_UART_init(&g_mss_uart1_lo, MSS_UART_115200_BAUD,
                  MSS_UART_DATA_8_BITS | MSS_UART_NO_PARITY | MSS_UART_ONE_STOP_BIT);
    MSS_UART_polled_tx_string(&g_mss_uart1_lo, g_message2);

    MSS_SPI_init(&g_mss_spi1_lo);
    MSS_TIM1_init(TIMER_LO, MSS_TIMER_ONE_SHOT_MODE);
    MSS_SPI_configure_master_mode(&g_mss_spi1_lo, MSS_SPI_SLAVE_0, MSS_SPI_MODE0,
                                  4u, MSS_SPI_BLOCK_TRANSFER_FRAME_SIZE,
                                  mss_spi_overflow_handler);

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

    MSS_I2C_init(I2C_MASTER, MASTER_SER_ADDR, MSS_I2C_PCLK_DIV_192);
    MSS_I2C_register_transfer_completion_handler(I2C_MASTER, i2c0_completion_handler);

    ILI9488_Init();
    mXT336U_Init();
    setRotation(1);

    /* --- LVGL v9 Initialization --- */
    lv_init();

    lv_display_t * disp = lv_display_create(DISP_HOR_RES, DISP_VER_RES);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB888);
    lv_display_set_flush_cb(disp, my_disp_flush);
    lv_display_set_buffers(disp, s_draw_buf1, NULL, sizeof(s_draw_buf1),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);


    lv_indev_t * indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, my_touchpad_read);

    /* Launch the Widgets Demo (alternatives: lv_demo_benchmark(), lv_demo_music()) */
    lv_demo_widgets();

    while (1)
    {
        lv_timer_handler();
        delay_ms(5);
        lv_tick_inc(5);
    }
}
static void mss_spi_overflow_handler(
    uint8_t mss_spi_core)
{
    if (mss_spi_core)
    {
        /* reset SPI1 */
        (void)mss_config_clk_rst(MSS_PERIPH_SPI1,
                                 (uint8_t)1,
                                 PERIPHERAL_OFF);

        /* Take SPI1 out of reset. */
        (void)mss_config_clk_rst(MSS_PERIPH_SPI1,
                                 (uint8_t)1,
                                 PERIPHERAL_ON);
    }
    else
    {
        /* reset SPI0 */
        (void)mss_config_clk_rst(MSS_PERIPH_SPI0,
                                 (uint8_t)1,
                                 PERIPHERAL_OFF);

        /* Take SPI0 out of reset. */
        (void)mss_config_clk_rst(MSS_PERIPH_SPI0,
                                 (uint8_t)1,
                                 PERIPHERAL_ON);
    }
}