/******************************************************************************
 * Copyright 2019 Microchip FPGA Embedded Systems Solutions.
 *
 * SPDX-License-Identifier: MIT
 *
 * @file u54_1.c
 *
 * @author Microchip FPGA Embedded Systems Solutions
 *
 * @brief Application code running on U54_1.
 *
 * Example project demonstrate the Master Slave communication using internal
 * loopback mechanism.
 *
 */

#include <stdio.h>
#include <string.h>
#include "pic64gx_hal/mss_hal.h"
#include "drivers/mss/mss_spi/mss_spi.h"
#include "drivers/mss/mss_mmuart/mss_uart.h"
#include "drivers/mss/mss_gpio/mss_gpio.h"
#include "ili9488/ILI9488.h"
#include "drivers/mss/mss_i2c/mss_i2c.h"
#include "mXT336U/mXT336U.h"
#include "mss_timer/mss_timer.h"

#include "fonts/008_Open_Sans_Bold.h"
#include "fonts/009_Open_Sans_Bold.h"
#include "fonts/010_Open_Sans_Bold.h"
#include "fonts/012_Open_Sans_Bold.h"
#include "fonts/014_Open_Sans_Bold.h"
#include "fonts/016_Open_Sans_Bold.h"
#include "fonts/018_Open_Sans_Bold.h"
#include "fonts/020_Open_Sans_Bold.h"
#include "fonts/022_Open_Sans_Bold.h"
#include "fonts/024_Open_Sans_Bold.h"
#include "fonts/026_Open_Sans_Bold.h"
#include "fonts/028_Open_Sans_Bold.h"
#include "fonts/036_Open_Sans_Bold.h"
#include "fonts/048_Open_Sans_Bold.h"
#include "fonts/072_Open_Sans_Bold.h"
#include "fonts/096_Open_Sans_Bold.h"
#include "fonts/112_Open_Sans_Bold.h"
#include "fonts/128_Open_Sans_Bold.h"

#define _Open_Sans_Bold_8 &Open_Sans_Bold_8
#define _Open_Sans_Bold_9 &Open_Sans_Bold_9
#define _Open_Sans_Bold_10 &Open_Sans_Bold_10
#define _Open_Sans_Bold_11 &Open_Sans_Bold_11
#define _Open_Sans_Bold_12 &Open_Sans_Bold_12
#define _Open_Sans_Bold_14 &Open_Sans_Bold_14
#define _Open_Sans_Bold_16 &Open_Sans_Bold_16
#define _Open_Sans_Bold_18 &Open_Sans_Bold_18
#define _Open_Sans_Bold_20 &Open_Sans_Bold_20
#define _Open_Sans_Bold_22 &Open_Sans_Bold_22
#define _Open_Sans_Bold_24 &Open_Sans_Bold_24
#define _Open_Sans_Bold_26 &Open_Sans_Bold_26
#define _Open_Sans_Bold_28 &Open_Sans_Bold_28
#define _Open_Sans_Bold_36 &Open_Sans_Bold_36
#define _Open_Sans_Bold_48 &Open_Sans_Bold_48
#define _Open_Sans_Bold_72 &Open_Sans_Bold_72
#define _Open_Sans_Bold_96 &Open_Sans_Bold_96
#define _Open_Sans_Bold_112 &Open_Sans_Bold_112
#define _Open_Sans_Bold_128 &Open_Sans_Bold_128

static void mss_spi_overflow_handler(uint8_t mss_spi_core);
/*------------------------------------------------------------------------------
  I2C-1 completion handler
 */
void i2c0_completion_handler(mss_i2c_instance_t *instance, mss_i2c_status_t status)
{
    if (status == MSS_I2C_SUCCESS)
    {
    }
    else
    {
        ASSERT(0);
    }
}
#define I2C_MASTER &g_mss_i2c0_lo
/*------------------------------------------------------------------------------
 * I2C master serial address.
 */
#define MASTER_SER_ADDR 0x21

/*-----------------------------------------------------------------------------
 * I2C slave serial address.
 */
#define SLAVE_SER_ADDR 0x20
#define CURREN_SNSOR_ADDR 0x10

extern void delay_ms(uint32_t ms);
char buf1[20], buf[20];

#define RED2RED 0
#define GREEN2GREEN 1
#define BLUE2BLUE 2
#define BLUE2RED 3
#define GREEN2RED 4
#define RED2GREEN 5
#define BWHITE 6
// #define Aqua 7

#define BYELLOW 8
/* USER CODE END Includes */

/**************************************************************************/ 
/**
 * Macro definitions
*/
uint8_t g_message2[] =
    "\r\n\r\n\r\n **** PIC64GX display example ****\r\n\r\n\r\n";

/**************************************************************************/ /**
* Main function for the hart1(U54 processor).
* Application code running on hart1 is placed here.
* U54 harts are not used and they are kept in WFI
*/
void u54_1(void)
{

#if (IMAGE_LOADED_BY_BOOTLOADER == 0)

    /*Put this hart into WFI.*/
    clear_soft_interrupt();
    set_csr(mie, MIP_MSIP);

    do
    {
        __asm("wfi");
    } while (0 == (read_csr(mip) & MIP_MSIP));

    /* The hart is out of WFI, clear the SW interrupt. Hear onwards Application
     * can enable and use any interrupts as required */
    clear_soft_interrupt();
#endif

    /*Reset SPI0 and SPI1*/
    (void)mss_config_clk_rst(MSS_PERIPH_SPI1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_MMUART1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO2, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_GPIO1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_I2C0, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_TIMER, (uint8_t)1, PERIPHERAL_ON);

    MSS_UART_init(&g_mss_uart1_lo, MSS_UART_115200_BAUD, MSS_UART_DATA_8_BITS | MSS_UART_NO_PARITY | MSS_UART_ONE_STOP_BIT);

    MSS_UART_polled_tx_string(&g_mss_uart1_lo, g_message2);

    /* Initialize and configure SPI1 as master */
    MSS_SPI_init(&g_mss_spi1_lo);
    MSS_TIM1_init(TIMER_LO, MSS_TIMER_ONE_SHOT_MODE);

    MSS_SPI_configure_master_mode(&g_mss_spi1_lo, MSS_SPI_SLAVE_0, MSS_SPI_MODE0, 8u, MSS_SPI_BLOCK_TRANSFER_FRAME_SIZE, mss_spi_overflow_handler);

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

    // /*-------------------------------------------------------------------------
    //  * Initialize the MSS I2C master Driver
    //  */
    MSS_I2C_init(I2C_MASTER, MASTER_SER_ADDR, MSS_I2C_PCLK_DIV_192);
    MSS_I2C_register_transfer_completion_handler(I2C_MASTER, i2c0_completion_handler);

    ILI9488_Init();
    mXT336U_Init();

    setRotation(1);

    ILI9341_Fill_Screen(WHITE);

    LCD_Font(165, 25, "Slider 1", _Open_Sans_Bold_24, 1, BLACK);
    LCD_Font(165, 80, "Slider 2", _Open_Sans_Bold_24, 1, BLACK);
    LCD_Font(165, 145, "Slider 3", _Open_Sans_Bold_24, 1, BLACK);
    LCD_Rect_Round(165, 30, 280, 20, 5, 1, BLUE);
    LCD_Rect_Round(165, 90, 280, 20, 5, 1, RED);
    LCD_Rect_Round(165, 150, 280, 20, 5, 1, BLACK);
    LCD_Rect_Round_Fill(165, 30, 140, 20, 5, BLUE);
    LCD_Rect_Round_Fill(165, 90, 70, 20, 5, RED);
    LCD_Rect_Round_Fill(165, 150, 210, 20, 5, GREEN);
    LCD_Rect_Round_Fill(190, 200, 100, 50, 5, GREEN_D);
    LCD_Rect_Round_Fill(315, 200, 100, 50, 5, GREEN_D);
    LCD_Font(200, 230, "LED ON", _Open_Sans_Bold_20, 1, WHITE);
    LCD_Font(320, 230, "LED OFF", _Open_Sans_Bold_20, 1, WHITE);
    LCD_Rect_Round_Fill(190, 260, 100, 50, 5, GREEN_D);
    LCD_Rect_Round_Fill(315, 260, 100, 50, 5, GREEN_D);
    LCD_Font(200, 290, "LED ON", _Open_Sans_Bold_20, 1, WHITE);
    LCD_Font(320, 290, "LED OFF", _Open_Sans_Bold_20, 1, WHITE);

    ringMeter1(500, 0, 1020, 25, 30, 60, 15, YELLOW, RED2RED);
    ringMeter1(750, 0, 1020, 25, 180, 60, 15, YELLOW, BLUE2BLUE);

    uint16_t touchx = 0, touchy = 0;
    while (1)
    {
        /* USER CODE END WHILE */
        touchx = getX();
        touchy = getY();

        if (touchx >= 155 && touchx <= 460 && touchy >= 20 && touchy <= 30)
        {

            LCD_Rect_Round_Fill(165, 30, 280, 20, 5, WHITE);
            LCD_Rect_Round(165, 30, 280, 20, 5, 1, BLUE);
            LCD_Rect_Round_Fill(165, 30, touchx - 155, 20, 5, BLUE);

            ringMeter1(touchx * 2, 0, 1020, 25, 30, 60, 15, YELLOW, RED2RED);
        }

        if (touchx >= 155 && touchx <= 460 && touchy >= 80 && touchy <= 100)
        {

            LCD_Rect_Round_Fill(165, 90, 280, 20, 5, WHITE);
            LCD_Rect_Round(165, 90, 280, 20, 5, 1, RED);
            LCD_Rect_Round_Fill(165, 90, touchx - 155, 20, 5, RED);

            ringMeter1(touchx * 2, 0, 1020, 25, 180, 60, 15, YELLOW, BLUE2BLUE);
        }

        if (touchx >= 155 && touchx <= 460 && touchy >= 140 && touchy <= 160)
        {

            LCD_Rect_Round_Fill(165, 150, 280, 20, 5, WHITE);
            LCD_Rect_Round(165, 150, 280, 20, 5, 1, GREEN);
            LCD_Rect_Round_Fill(165, 150, touchx - 155, 20, 5, GREEN);
        }

        if (touchx >= 180 && touchx <= 290 && touchy >= 190 && touchy <= 240)
        {
            MSS_GPIO_set_output(GPIO1_LO, MSS_GPIO_2, 1u);
        }

        if (touchx >= 180 && touchx <= 290 && touchy >= 250 && touchy <= 295)
        {

            MSS_GPIO_set_output(GPIO1_LO, MSS_GPIO_3, 1u);
        }

        if (touchx >= 325 && touchx <= 435 && touchy >= 190 && touchy <= 240)
        {

            MSS_GPIO_set_output(GPIO1_LO, MSS_GPIO_2, 0u);
        }

        if (touchx >= 325 && touchx <= 435 && touchy >= 250 && touchy <= 300)
        {

            MSS_GPIO_set_output(GPIO1_LO, MSS_GPIO_3, 0u);
        }
    }
}

/**************************************************************************/ 
/**
 * SPI buffer overflow handler
* This function is called by SPI driver in case of buffer overflow.
*/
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
