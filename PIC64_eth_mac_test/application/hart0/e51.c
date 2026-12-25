#include "pic64gx_hal/mss_hal.h"
#include "mss_mmuart/mss_uart.h"

volatile uint32_t count_sw_ints_h0 = 0U;
static const uint8_t g_e51_message[] = "\r\n Hello, World!\r\n";


void e51(void)
{
    volatile uint32_t icount = 0U;

    /* Clear pending software interrupt in case there was any. */
    clear_soft_interrupt();
    set_csr(mie, MIP_MSIP);

  (void) mss_config_clk_rst(MSS_PERIPH_MMUART0, (uint8_t) 0, PERIPHERAL_ON);

 MSS_UART_init(&g_mss_uart0_lo,
    MSS_UART_115200_BAUD,
    MSS_UART_DATA_8_BITS | MSS_UART_NO_PARITY | MSS_UART_ONE_STOP_BIT);
/* Message on uart0 */
    MSS_UART_polled_tx(&g_mss_uart0_lo, g_e51_message, sizeof(g_e51_message) - 1U);
    /* Raise software interrupt to wake hart 1 */
    raise_soft_interrupt(1U);

    __enable_irq();

    while (1U)
    {
    }

    /* never return */
}

/* hart0 Software interrupt handler */
void Software_h0_IRQHandler(void)
{
    uint64_t hart_id = read_csr(mhartid);
    count_sw_ints_h0++;
}
