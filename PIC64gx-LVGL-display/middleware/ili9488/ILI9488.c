/*
 * ILI9488.c
 * Fully adapted for Microchip PolarFire SoC MSS SPI/GPIO
 */

#include "ILI9488.h"
#include "stdlib.h"
#include <stdbool.h>
#include <string.h>
#include "mss_timer/mss_timer.h"
#include "pic64gx_hal/mss_hal.h"

void delay_ms(uint32_t ms)
{
	const uint32_t ticks_per_ms = BSP_SETTING_MSS_APB_AHB_CLK / 1000U;

	while (ms > 0U)
	{
		/* Chunk to max 1000 ms per load to avoid uint32_t overflow */
		uint32_t chunk_ms = (ms > 1000U) ? 1000U : ms;

		MSS_TIM1_stop(TIMER_LO);
		MSS_TIM1_clear_irq(TIMER_LO);
		MSS_TIM1_load_immediate(TIMER_LO, chunk_ms * ticks_per_ms);
		MSS_TIM1_start(TIMER_LO);

		/* Poll Raw Interrupt Status (TIM1_RIS bit 0 asserts on terminal count) */
		while ((TIMER_LO->TIM1_RIS & 1U) == 0U)
		{
		}

		MSS_TIM1_stop(TIMER_LO);
		MSS_TIM1_clear_irq(TIMER_LO);

		ms -= chunk_ms;
	}
}

long map(long x, long in_min, long in_max, long out_min, long out_max)
{
	return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

#define swap(a, b)     \
	{                  \
		int16_t t = a; \
		a = b;         \
		b = t;         \
	}

uint8_t tabcolor;
uint8_t mySPCR;

int16_t WIDTH;
int16_t HEIGHT;
int16_t _width;
int16_t _height;
int16_t cursor_x;
int16_t cursor_y;
uint16_t textcolor;
uint16_t textbgcolor;
uint8_t textsize_x;
uint8_t textsize_y;
uint8_t rotation;

void ILI9488_Init(void)
{
	MSS_GPIO_set_output(TFT_RST_GPIO_Port, TFT_RST_Pin, 0u);
	delay_ms(10);
	MSS_GPIO_set_output(TFT_RST_GPIO_Port, TFT_RST_Pin, 1u);

	_width = ILI9488_TFTWIDTH;
	_height = ILI9488_TFTHEIGHT;

	lcd_write_command(0xE0); // P-Gamma
	lcd_write_data(0x00);
	lcd_write_data(0x13);
	lcd_write_data(0x18);
	lcd_write_data(0x04);
	lcd_write_data(0x0F);
	lcd_write_data(0x06);
	lcd_write_data(0x3A);
	lcd_write_data(0x56);
	lcd_write_data(0x4D);
	lcd_write_data(0x03);
	lcd_write_data(0x0A);
	lcd_write_data(0x06);
	lcd_write_data(0x30);
	lcd_write_data(0x3E);
	lcd_write_data(0x0F);
	lcd_write_command(0XE1); // N-Gamma
	lcd_write_data(0x00);
	lcd_write_data(0x13);
	lcd_write_data(0x18);
	lcd_write_data(0x01);
	lcd_write_data(0x11);
	lcd_write_data(0x06);
	lcd_write_data(0x38);
	lcd_write_data(0x34);
	lcd_write_data(0x4D);
	lcd_write_data(0x06);
	lcd_write_data(0x0D);
	lcd_write_data(0x0B);
	lcd_write_data(0x31);
	lcd_write_data(0x37);
	lcd_write_data(0x0F);
	lcd_write_command(0xC0);
	lcd_write_data(0x18);
	lcd_write_data(0x16);
	lcd_write_command(0xC1);
	lcd_write_data(0x45);
	lcd_write_command(0xC5); // VCOM
	lcd_write_data(0x00);
	lcd_write_data(0x63);
	lcd_write_data(0x01);

	lcd_write_command(0x36); // RAM address mode
	lcd_write_data(0xF8);

	lcd_write_command(0x3A); // Interface Mode Control
	lcd_write_data(0x66);	 // 18-bit serial mode required for ILI9488 SPI
	lcd_write_command(0xB0); // Interface Mode Control
	lcd_write_data(0x80);	 // SDO not in use
	// lcd_write_command(0xB1); //Frame rate 70HZ
	// lcd_write_data(0x00); //
	// lcd_write_data(0x10);
	lcd_write_command(0xB1); // Frame Rate Control (Normal Mode)
	lcd_write_data(0xA0);	 // 60 Hz (try 0xB0 for ~70 Hz)
	lcd_write_data(0x11);	 // RTNA = 17 clocks (default)

	lcd_write_command(0xB4);
	lcd_write_data(0x02);

	lcd_write_command(0xB6); // RGB/MCU Interface Control
	lcd_write_data(0x02);

	lcd_write_command(0xE9);
	lcd_write_data(0x00);
	lcd_write_command(0xF7);
	lcd_write_data(0xA9);
	lcd_write_data(0x51);
	lcd_write_data(0x2C);
	lcd_write_data(0x82);
	lcd_write_command(0x11);
	delay_ms(120);
	lcd_write_command(0x20);

	delay_ms(120);
	lcd_write_command(0x29);
}

void setAddrWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
	writecommand(ILI9488_CASET); // Column addr set
	writedata(x0 >> 8);
	writedata(x0 & 0xFF); // XSTART
	writedata(x1 >> 8);
	writedata(x1 & 0xFF);		 // XEND
	writecommand(ILI9488_PASET); // Row addr set
	writedata(y0 >> 8);
	writedata(y0 & 0xff); // YSTART
	writedata(y1 >> 8);
	writedata(y1 & 0xff);		 // YEND
	writecommand(ILI9488_RAMWR); // write to RAM
}

void setScrollArea(uint16_t topFixedArea, uint16_t bottomFixedArea)
{
	writecommand(0x33); // Vertical scroll definition
	writedata(topFixedArea >> 8);
	writedata(topFixedArea);
	writedata((_height - topFixedArea - bottomFixedArea) >> 8);
	writedata(_height - topFixedArea - bottomFixedArea);
	writedata(bottomFixedArea >> 8);
	writedata(bottomFixedArea);
}

void scroll(uint16_t pixels)
{
	writecommand(0x37); // Vertical scrolling start address
	writedata(pixels >> 8);
	writedata(pixels);
}

void pushColor(uint16_t color)
{
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
	write16BitColor(color);
	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void pushColors(uint16_t *data, uint8_t len, uint8_t first)
{
	uint16_t color;
	uint8_t buff[len * 3];
	uint16_t count = 0;
	uint8_t lencount = len;

	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
	if (first == 1)
	{
		MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1);
	}

	while (lencount--)
	{
		color = *data++;
		buff[count++] = (((color & 0xF800) >> 11) * 255) / 31;
		buff[count++] = (((color & 0x07E0) >> 5) * 255) / 63;
		buff[count++] = ((color & 0x001F) * 255) / 31;
	}

	MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, buff, len * 3, 0, 0);
	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void drawImage(const uint8_t *img, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
	if ((x >= _width) || (y >= _height))
		return;
	if ((x + w - 1) >= _width)
		w = _width - x;
	if ((y + h - 1) >= _height)
		h = _height - y;

	setAddrWindow(x, y, x + w - 1, y + h - 1);
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	uint8_t linebuff[w * 3 + 1];
	uint32_t count = 0;

	for (uint16_t i = 0; i < h; i++)
	{
		uint16_t pixcount = 0;
		for (uint16_t o = 0; o < w; o++)
		{
			uint8_t b1 = img[count];
			count++;
			uint8_t b2 = img[count];
			count++;
			uint16_t color = b1 << 8 | b2;
			linebuff[pixcount] = (((color & 0xF800) >> 11) * 255) / 31;
			pixcount++;
			linebuff[pixcount] = (((color & 0x07E0) >> 5) * 255) / 63;
			pixcount++;
			linebuff[pixcount] = ((color & 0x001F) * 255) / 31;
			pixcount++;
		}
		// Fixed: Converted from HAL_SPI_Transmit to MSS_SPI_transfer_block
		MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, linebuff, w * 3, 0, 0);
	}

	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void fillScreen(uint16_t color)
{
	fillRect(0, 0, _width, _height, color);
}

void drawPixel(int16_t x, int16_t y, uint16_t color)
{
	if ((x < 0) || (x >= _width) || (y < 0) || (y >= _height))
		return;

	setAddrWindow(x, y, x + 1, y + 1);
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
	write16BitColor(color);
	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}
void FlushRGB565(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, const uint16_t *color_p)
{
	static uint8_t spi_buf[480 * 3]; /* 1 full landscape line (1440 bytes) */
	uint32_t total_px = (uint32_t)(x2 - x1 + 1U) * (uint32_t)(y2 - y1 + 1U);

	setAddrWindow(x1, y1, x2, y2);
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	while (total_px > 0U)
	{
		uint32_t chunk = (total_px > 480U) ? 480U : total_px;
		uint32_t idx = 0U;

		for (uint32_t i = 0U; i < chunk; i++)
		{
			uint16_t c = *color_p++;
			spi_buf[idx++] = (uint8_t)((c >> 8) & 0xF8U); /* R (bits 7..3) */
			spi_buf[idx++] = (uint8_t)((c >> 3) & 0xFCU); /* G (bits 7..2) */
			spi_buf[idx++] = (uint8_t)((c << 3) & 0xF8U); /* B (bits 7..3) */
		}

		MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, spi_buf, (uint16_t)(chunk * 3U), 0, 0);
		total_px -= chunk;
	}

	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void FlushRGB888(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, const uint8_t *px_map)
{
    uint32_t total_bytes = (uint32_t)(x2 - x1 + 1U) * (uint32_t)(y2 - y1 + 1U) * 3U;

    setAddrWindow(x1, y1, x2, y2);
    MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
    MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

    /* Chunk to <= 32768 bytes because MSS_SPI_transfer_block takes a uint16_t length */
    while (total_bytes > 0U)
    {
        uint16_t chunk = (total_bytes > 32768U) ? 32768U : (uint16_t)total_bytes;
        MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, px_map, chunk, 0, 0);
        px_map += chunk;
        total_bytes -= chunk;
    }

    MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color)
{
	if ((x >= _width) || (y >= _height))
		return;

	if ((y + h - 1) >= _height)
		h = _height - y;

	setAddrWindow(x, y, x, y + h - 1);
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	while (h--)
	{
		write16BitColor(color);
	}
	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color)
{
	if ((x >= _width) || (y >= _height))
		return;
	if ((x + w - 1) >= _width)
		w = _width - x;

	setAddrWindow(x, y, x + w - 1, y);
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	while (w--)
	{
		write16BitColor(color);
	}
	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color)
{
	if (x0 == x1)
	{
		if (y0 > y1)
			_swap_int16_t(y0, y1);
		drawFastVLine(x0, y0, y1 - y0 + 1, color);
	}
	else if (y0 == y1)
	{
		if (x0 > x1)
			_swap_int16_t(x0, x1);
		drawFastHLine(x0, y0, x1 - x0 + 1, color);
	}
	else
	{
		writeLine(x0, y0, x1, y1, color);
	}
}

void writeLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color)
{

	int16_t steep = abs(y1 - y0) > abs(x1 - x0);
	if (steep)
	{
		_swap_int16_t(x0, y0);
		_swap_int16_t(x1, y1);
	}

	if (x0 > x1)
	{
		_swap_int16_t(x0, x1);
		_swap_int16_t(y0, y1);
	}

	int16_t dx, dy;
	dx = x1 - x0;
	dy = abs(y1 - y0);

	int16_t err = dx / 2;
	int16_t ystep;

	if (y0 < y1)
	{
		ystep = 1;
	}
	else
	{
		ystep = -1;
	}

	for (; x0 <= x1; x0++)
	{
		if (steep)
		{
			drawPixel(y0, x0, color);
		}
		else
		{
			drawPixel(x0, y0, color);
		}
		err -= dy;
		if (err < 0)
		{
			y0 += ystep;
			err += dx;
		}
	}
}

void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
	if ((x >= _width) || (y >= _height))
		return;
	if ((x + w - 1) >= _width)
		w = _width - x;
	if ((y + h - 1) >= _height)
		h = _height - y;

	setAddrWindow(x, y, x + w - 1, y + h - 1);

	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1u);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	for (y = h; y > 0; y--)
	{
		for (x = w; x > 0; x--)
		{
			write16BitColor(color);
		}
	}

	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

// void setRotation(uint8_t r)
//{
//	writecommand(ILI9488_MADCTL);
//	rotation = r % 4; // can't be higher than 3
//	switch (rotation) {
//	case 0:
//		writedata(MADCTL_MX | MADCTL_BGR);
//		_width = ILI9488_TFTWIDTH;
//		_height = ILI9488_TFTHEIGHT;
//		break;
//	case 1:
//		writedata(MADCTL_MV | MADCTL_BGR);
//		_width = ILI9488_TFTHEIGHT;
//		_height = ILI9488_TFTWIDTH;
//		break;
//	case 2:
//		writedata(MADCTL_MY | MADCTL_BGR);
//		_width = ILI9488_TFTWIDTH;
//		_height = ILI9488_TFTHEIGHT;
//		break;
//	case 3:
//		writedata(MADCTL_MX | MADCTL_MY | MADCTL_MV | MADCTL_BGR);
//		_width = ILI9488_TFTHEIGHT;
//		_height = ILI9488_TFTWIDTH;
//		break;
//	}
// }

void setRotation(uint8_t r)
{
	writecommand(ILI9488_MADCTL);
	rotation = r % 4; // can't be higher than 3
	switch (rotation)
	{
	case 0:
		writedata(MADCTL_MX | MADCTL_RGB);
		_width = ILI9488_TFTWIDTH;
		_height = ILI9488_TFTHEIGHT;
		break;
	case 1:
		writedata(MADCTL_MV | MADCTL_RGB);
		_width = ILI9488_TFTHEIGHT;
		_height = ILI9488_TFTWIDTH;
		break;
	case 2:
		writedata(MADCTL_MY | MADCTL_RGB);
		_width = ILI9488_TFTWIDTH;
		_height = ILI9488_TFTHEIGHT;
		break;
	case 3:
		writedata(MADCTL_MX | MADCTL_MY | MADCTL_MV | MADCTL_RGB);
		_width = ILI9488_TFTHEIGHT;
		_height = ILI9488_TFTWIDTH;
		break;
	}
}

void invertDisplay(uint8_t i)
{
	writecommand(i ? ILI9488_INVON : ILI9488_INVOFF);
}

uint16_t color565(uint8_t r, uint8_t g, uint8_t b)
{
	return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

void spiwrite(uint8_t data)
{
	MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, &data, 1, 0, 0);
}

void writecommand(uint8_t c)
{
	lcd_write_command(c); // Alias
}

void lcd_write_command(uint8_t c)
{
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 0);		  // DC Low
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0); // CS Low

	MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, &c, 1, 0, 0);

	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0); // CS High
}

void write16BitColor(uint16_t color)
{
	uint8_t r = (color & 0xF800) >> 11;
	uint8_t g = (color & 0x07E0) >> 5;
	uint8_t b = color & 0x001F;

	r = (r * 255) / 31;
	g = (g * 255) / 63;
	b = (b * 255) / 31;

	uint8_t color_buf[3] = {r, g, b};
	MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, color_buf, 3, 0, 0);
}

void writedata(uint8_t d)
{
	lcd_write_data(d); // Alias
}

void lcd_write_data(uint8_t d)
{
	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1);		  // DC High
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0); // CS Low

	MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, &d, 1, 0, 0);

	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0); // CS High
}

void testLines(uint8_t color)
{
	int x1, y1, x2, y2, w = _width, h = _height;
	fillScreen(BLACK);

	x1 = y1 = 0;
	y2 = h - 1;

	for (x2 = 0; x2 < w; x2 += 6)
		drawLine(x1, y1, x2, y2, color);
	x2 = w - 1;
	for (y2 = 0; y2 < h; y2 += 6)
		drawLine(x1, y1, x2, y2, color);
	fillScreen(BLACK);

	x1 = w - 1;
	y1 = 0;
	y2 = h - 1;

	for (x2 = 0; x2 < w; x2 += 6)
		drawLine(x1, y1, x2, y2, color);
	x2 = 0;
	for (y2 = 0; y2 < h; y2 += 6)
		drawLine(x1, y1, x2, y2, color);

	fillScreen(BLACK);

	x1 = 0;
	y1 = h - 1;
	y2 = 0;

	for (x2 = 0; x2 < w; x2 += 6)
		drawLine(x1, y1, x2, y2, color);
	x2 = w - 1;
	for (y2 = 0; y2 < h; y2 += 6)
		drawLine(x1, y1, x2, y2, color);

	fillScreen(BLACK);

	x1 = w - 1;
	y1 = h - 1;
	y2 = 0;

	for (x2 = 0; x2 < w; x2 += 6)
		drawLine(x1, y1, x2, y2, color);
	x2 = 0;
	for (y2 = 0; y2 < h; y2 += 6)
		drawLine(x1, y1, x2, y2, color);
}

void ILI9341_Draw_Colour(uint16_t Colour)
{
	// Fixed: Replaced HAL DMA functionality with proper MSS SPI block transmission
	uint8_t r = (Colour & 0xF800) >> 11;
	uint8_t g = (Colour & 0x07E0) >> 5;
	uint8_t b = Colour & 0x001F;

	r = (r * 255) / 31;
	g = (g * 255) / 63;
	b = (b * 255) / 31;

	unsigned char TempBuffer[3] = {r, g, b};

	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	for (uint32_t j = 0; j < 480 * 320; j++)
	{
		MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, TempBuffer, 3, 0, 0);
	}
	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void ILI9341_Draw_Colour_Burst(uint16_t Colour, uint32_t Size)
{
	uint32_t Buffer_Size = 0;
	if ((Size * 3) < BURST_MAX_SIZE)
	{
		Buffer_Size = Size;
	}
	else
	{
		Buffer_Size = BURST_MAX_SIZE / 3;
	}

	MSS_GPIO_set_output(TFT_DC_GPIO_Port, TFT_DC_Pin, 1);
	MSS_SPI_set_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);

	uint8_t r = (Colour & 0xF800) >> 11;
	uint8_t g = (Colour & 0x07E0) >> 5;
	uint8_t b = Colour & 0x001F;

	r = (r * 255) / 31;
	g = (g * 255) / 63;
	b = (b * 255) / 31;

	uint8_t burst_buffer[Buffer_Size * 3];
	for (uint32_t j = 0; j < (Buffer_Size * 3); j += 3)
	{
		burst_buffer[j] = r;
		burst_buffer[j + 1] = g;
		burst_buffer[j + 2] = b;
	}

	uint32_t Sending_Size = Size * 3;
	uint32_t Sending_in_Block = Sending_Size / (Buffer_Size * 3);
	uint32_t Remainder_from_block = Sending_Size % (Buffer_Size * 3);

	if (Sending_in_Block != 0)
	{
		for (uint32_t j = 0; j < Sending_in_Block; j++)
		{
			MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, burst_buffer, (Buffer_Size * 3), 0, 0);
		}
	}

	if (Remainder_from_block > 0)
	{
		MSS_SPI_transfer_block(&TFT_SPI_INSTANCE, burst_buffer, Remainder_from_block, 0, 0);
	}

	MSS_SPI_clear_slave_select(&TFT_SPI_INSTANCE, MSS_SPI_SLAVE_0);
}

void ILI9341_Fill_Screen(uint16_t Colour)
{
	setAddrWindow(0, 0, ILI9488_TFTHEIGHT - 1, ILI9488_TFTWIDTH - 1);
	ILI9341_Draw_Colour_Burst(Colour, ILI9488_TFTWIDTH * ILI9488_TFTHEIGHT);
}

void ILI9341_Fill_Screen1(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t Colour)
{
	setAddrWindow(x, y, h - 1, w - 1);
	ILI9341_Draw_Colour_Burst(Colour, w * h);
}

void LCD_Char(int16_t x, int16_t y, const GFXglyph *glyph, const GFXfont *font, uint8_t size, uint32_t color24)
{
	uint8_t *bitmap = font->bitmap;
	uint16_t bo = glyph->bitmapOffset;
	uint8_t bits = 0, bit = 0;
	uint16_t set_pixels = 0;
	uint8_t cur_x, cur_y;
	for (cur_y = 0; cur_y < glyph->height; cur_y++)
	{
		for (cur_x = 0; cur_x < glyph->width; cur_x++)
		{
			if (bit == 0)
			{
				bits = (*(const unsigned char *)(&bitmap[bo++]));
				bit = 0x80;
			}
			if (bits & bit)
				set_pixels++;
			else if (set_pixels > 0)
			{
				fillRect(x + (glyph->xOffset + cur_x - set_pixels) * size, y + (glyph->yOffset + cur_y) * size, size * set_pixels, size, color24);
				set_pixels = 0;
			}
			bit >>= 1;
		}
		if (set_pixels > 0)
		{
			fillRect(x + (glyph->xOffset + cur_x - set_pixels) * size, y + (glyph->yOffset + cur_y) * size, size * set_pixels, size, color24);
			set_pixels = 0;
		}
	}
}

void LCD_Font(uint16_t x, uint16_t y, const char *text, const GFXfont *p_font, uint8_t size, uint32_t color24)
{
	int16_t cursor_x = x;
	int16_t cursor_y = y;
	GFXfont font;
	memcpy(&font, p_font, sizeof(GFXfont));
	for (uint16_t text_pos = 0; text_pos < strlen(text); text_pos++)
	{
		char c = text[text_pos];
		if (c == '\n')
		{
			cursor_x = x;
			cursor_y += font.yAdvance * size;
		}
		else if (c >= font.first && c <= font.last && c != '\r')
		{
			GFXglyph glyph;
			memcpy(&glyph, &font.glyph[c - font.first], sizeof(GFXglyph));
			LCD_Char(cursor_x, cursor_y, &glyph, &font, size, color24);
			cursor_x += glyph.xAdvance * size;
		}
	}
}

void fillTriangle(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
	int16_t a, b, y, last;

	if (y0 > y1)
	{
		swap(y0, y1);
		swap(x0, x1);
	}
	if (y1 > y2)
	{
		swap(y2, y1);
		swap(x2, x1);
	}
	if (y0 > y1)
	{
		swap(y0, y1);
		swap(x0, x1);
	}

	if (y0 == y2)
	{
		a = b = x0;
		if (x1 < a)
			a = x1;
		else if (x1 > b)
			b = x1;
		if (x2 < a)
			a = x2;
		else if (x2 > b)
			b = x2;
		drawFastHLine(a, y0, b - a + 1, color);
		return;
	}

	int16_t
		dx01 = x1 - x0,
		dy01 = y1 - y0,
		dx02 = x2 - x0,
		dy02 = y2 - y0,
		dx12 = x2 - x1,
		dy12 = y2 - y1;
	int32_t
		sa = 0,
		sb = 0;

	if (y1 == y2)
		last = y1;
	else
		last = y1 - 1;

	for (y = y0; y <= last; y++)
	{
		a = x0 + sa / dy01;
		b = x0 + sb / dy02;
		sa += dx01;
		sb += dx02;
		if (a > b)
			swap(a, b);
		drawFastHLine(a, y, b - a + 1, color);
	}

	sa = dx12 * (y - y1);
	sb = dx02 * (y - y0);
	for (; y <= y2; y++)
	{
		a = x1 + sa / dy12;
		b = x0 + sb / dy02;
		sa += dx12;
		sb += dx02;
		if (a > b)
			swap(a, b);
		drawFastHLine(a, y, b - a + 1, color);
	}
}

uint16_t rainbow(uint16_t value)
{
	uint16_t red = 0;
	uint16_t green = 0;
	uint16_t blue = 0;

	uint16_t quadrant = value / 32;

	if (quadrant == 0)
	{
		blue = 31;
		green = 2 * (value % 32);
		red = 0;
	}
	if (quadrant == 1)
	{
		blue = 31 - (value % 32);
		green = 63;
		red = 0;
	}
	if (quadrant == 2)
	{
		blue = 0;
		green = 63;
		red = value % 32;
	}
	if (quadrant == 3)
	{
		blue = 0;
		green = 63 - 2 * (value % 32);
		red = 31;
	}
	return (red << 11) + (green << 5) + blue;
}

int ringMeter1(int value, int vmin, int vmax, int x, int y, int r, int w, uint16_t bcolor, uint16_t scheme)
{
	x += r;
	y += r;
	int angle = 150;
	int v = map(value, vmin, vmax, -angle, angle);
	uint16_t seg = 5;
	uint16_t inc = 5;

	for (int i = -angle; i < angle; i += inc)
	{
		int colour = 0;
		switch (scheme)
		{
		case 0:
			colour = RED;
			break;
		case 1:
			colour = GREEN;
			break;
		case 2:
			colour = BLUE;
			break;
		case 3:
			colour = rainbow(map(i, -angle, angle, 0, 127));
			break;
		case 4:
			colour = rainbow(map(i, -angle, angle, 63, 127));
			break;
		case 5:
			colour = rainbow(map(i, -angle, angle, 127, 63));
			break;
		case 6:
			colour = BLACK;
			break;
		case 7:
			colour = PINK;
			break;
		default:
			colour = BLUE;
			break;
		}

		float sx = cos((i - 90) * 0.0174532925);
		float sy = sin((i - 90) * 0.0174532925);
		uint16_t x0 = sx * (r - w) + x;
		uint16_t y0 = sy * (r - w) + y;
		uint16_t x1 = sx * r + x;
		uint16_t y1 = sy * r + y;

		float sx2 = cos((i + seg - 90) * 0.0174532925);
		float sy2 = sin((i + seg - 90) * 0.0174532925);
		int x2 = sx2 * (r - w) + x;
		int y2 = sy2 * (r - w) + y;
		int x3 = sx2 * r + x;
		int y3 = sy2 * r + y;

		if (i < v)
		{
			fillTriangle(x0, y0, x1, y1, x2, y2, colour);
			fillTriangle(x1, y1, x2, y2, x3, y3, colour);
		}
		else
		{
			fillTriangle(x0, y0, x1, y1, x2, y2, bcolor);
			fillTriangle(x1, y1, x2, y2, x3, y3, bcolor);
		}
	}
	return x + r;
}

void LCD_Circle_Helper(int16_t x0, int16_t y0, int16_t r, uint8_t cornername, uint8_t size, uint32_t color24)
{
	int16_t f = 1 - r;
	int16_t ddF_x = 1;
	int16_t ddF_y = -2 * r;
	int16_t x = 0;
	int16_t y = r;

	while (x < y)
	{
		if (f >= 0)
		{
			y--;
			ddF_y += 2;
			f += ddF_y;
		}
		x++;
		ddF_x += 2;
		f += ddF_x;
		if (cornername & 0x4)
		{
			fillRect(x0 + x, y0 + y, size, size, color24);
			fillRect(x0 + y, y0 + x, size, size, color24);
		}
		if (cornername & 0x2)
		{
			fillRect(x0 + x, y0 - y, size, size, color24);
			fillRect(x0 + y, y0 - x, size, size, color24);
		}
		if (cornername & 0x8)
		{
			fillRect(x0 - y, y0 + x, size, size, color24);
			fillRect(x0 - x, y0 + y, size, size, color24);
		}
		if (cornername & 0x1)
		{
			fillRect(x0 - y, y0 - x, size, size, color24);
			fillRect(x0 - x, y0 - y, size, size, color24);
		}
	}
}

void LCD_Line(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint8_t size, uint32_t color24)
{
	int deltaX = abs(x2 - x1);
	int deltaY = abs(y2 - y1);
	int signX = x1 < x2 ? 1 : -1;
	int signY = y1 < y2 ? 1 : -1;
	int error = deltaX - deltaY;
	int error2 = 0;
	for (;;)
	{
		fillRect(x1, y1, size, size, color24);
		if (x1 == x2 && y1 == y2)
			break;
		error2 = error * 2;
		if (error2 > -deltaY)
		{
			error -= deltaY;
			x1 += signX;
		}
		if (error2 < deltaX)
		{
			error += deltaX;
			y1 += signY;
		}
	}
}

void LCD_Rect_Round(uint16_t x, uint16_t y, uint16_t length, uint16_t width, uint16_t r, uint8_t size, uint32_t color24)
{
	LCD_Line(x + r, y, x + length + size - r, y, size, color24);
	LCD_Line(x + r, y + width - 1, x + length + size - r, y + width - 1, size, color24);
	LCD_Line(x, y + r, x, y + width - size - r, size, color24);
	LCD_Line(x + length - 1, y + r, x + length - 1, y + width - size - r, size, color24);

	LCD_Circle_Helper(x + r, y + r, r, 1, size, color24);
	LCD_Circle_Helper(x + length - r - 1, y + r, r, 2, size, color24);
	LCD_Circle_Helper(x + length - r - 1, y + width - r - 1, r, 4, size, color24);
	LCD_Circle_Helper(x + r, y + width - r - 1, r, 8, size, color24);
}

void LCD_Circle_Fill_Helper(int16_t x0, int16_t y0, int16_t r, uint8_t cornername, int16_t delta, uint32_t color24)
{
	int16_t f = 1 - r;
	int16_t ddF_x = 1;
	int16_t ddF_y = -2 * r;
	int16_t x = 0;
	int16_t y = r;

	while (x < y)
	{
		if (f >= 0)
		{
			y--;
			ddF_y += 2;
			f += ddF_y;
		}
		x++;
		ddF_x += 2;
		f += ddF_x;

		if (cornername & 0x1)
		{
			LCD_Line(x0 + x, y0 - y, x0 + x, y0 - y + 2 * y + delta, 1, color24);
			LCD_Line(x0 + y, y0 - x, x0 + y, y0 - x + 2 * x + delta, 1, color24);
		}
		if (cornername & 0x2)
		{
			LCD_Line(x0 - x, y0 - y, x0 - x, y0 - y + 2 * y + delta, 1, color24);
			LCD_Line(x0 - y, y0 - x, x0 - y, y0 - x + 2 * x + delta, 1, color24);
		}
	}
}

void LCD_Rect_Round_Fill(uint16_t x, uint16_t y, uint16_t length, uint16_t width, uint16_t r, uint32_t color24)
{
	fillRect(x + r, y, length - 2 * r, width, color24);
	LCD_Circle_Fill_Helper(x + length - r - 1, y + r, r, 1, width - 2 * r - 1, color24);
	LCD_Circle_Fill_Helper(x + r, y + r, r, 2, width - 2 * r - 1, color24);
}
