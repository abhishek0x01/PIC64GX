#include "pic64gx_hal/mss_hal.h"
#include "mss_mmuart/mss_uart.h"
#include "mss_gpio/mss_gpio.h"
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdint.h>
#include "pic64gx_hal/common/nwc/mss_nwc_init.h"

#include "drivers/mss/mss_ethernet_mac/mss_ethernet_registers.h"
#include "drivers/mss/mss_ethernet_mac/mss_ethernet_mac_sw_cfg.h"
#include "drivers/mss/mss_ethernet_mac/mss_ethernet_mac_regs.h"
#include "drivers/mss/mss_ethernet_mac/mss_ethernet_mac.h"
#include "drivers/mss/mss_ethernet_mac/phy.h"

#include "inc/common.h"

#ifndef TARGET_DISCOVERY_KIT
#define TARGET_DISCOVERY_KIT
#endif

#if defined(MSS_MAC_USE_DDR) && (MSS_MAC_USE_DDR == MSS_MAC_MEM_CRYPTO)
#include "calini.h"
#endif

#define DEMO_UART       (&g_mss_uart1_lo)
#define PRINT_STRING(x) MSS_UART_polled_tx_string(DEMO_UART, (const uint8_t *)(x))

/* Not really public driver function but we need it for some test commands */
void msgmii_autonegotiate(const mss_mac_instance_t *this_mac);
void mac_task(void *pvParameters);

/* Debug register arrays from PHY drivers */
#if defined(TARGET_G5_SOC)
#if defined(MSS_MAC_USE_PHY_VSC8575) && (MSS_MAC_USE_PHY_VSC8575 || MSS_MAC_USE_PHY_VSC8575_LITE)
extern uint16_t VSC8575_reg_0[32];
extern uint16_t VSC8575_reg_1[16];
extern uint16_t VSC8575_reg_3[20];
extern uint16_t VSC8575_MSS_SGMII_reg16[17];
void dump_vsc8575_regs(mss_mac_instance_t *this_mac);
#endif

#if defined(MSS_MAC_USE_PHY_DP83867) && MSS_MAC_USE_PHY_DP83867
extern uint16_t TI_reg_0[32];
extern uint16_t TI_reg_1[25];
extern uint16_t TI_MSS_SGMII_reg[17];
void dump_ti_regs(mss_mac_instance_t *this_mac);
#endif

#if defined(MSS_MAC_USE_PHY_VSC8541) && MSS_MAC_USE_PHY_VSC8541
extern uint16_t VSC8541_reg_0[32];
extern uint16_t VSC8541_reg_1[16];
void dump_vsc8541_regs(mss_mac_instance_t *this_mac);
#endif

#if defined(MSS_MAC_USE_PHY_VSC8662) && MSS_MAC_USE_PHY_VSC8662
extern uint16_t VSC8662_reg_0[32];
extern uint16_t VSC8662_reg_1[16];
void dump_vsc8662_regs(mss_mac_instance_t *this_mac);
#endif

#if defined(MSS_MAC_USE_PHY_RTL8211) && MSS_MAC_USE_PHY_RTL8211
extern uint16_t RTL_reg_2[16];
void dump_rtl_regs(mss_mac_instance_t *this_mac);
#endif

#if defined(MSS_MAC_USE_PHY_VSC8221) && MSS_MAC_USE_PHY_VSC8221
extern uint16_t VSC8221_reg_0[32];
extern uint16_t VSC8221_reg_1[16];
void dump_vsc8221_regs(mss_mac_instance_t *this_mac);
#endif
#endif /* defined(TARGET_G5_SOC) */

/*
 * Align receive buffers on a 16-byte boundary for DMA / IEEE 1588 timestamping.
 */
#if defined(MSS_MAC_USE_DDR)
static uint8_t *g_mac_rx_buffer = 0;
#else
static uint8_t g_mac_rx_buffer[MSS_MAC_RX_RING_SIZE][MSS_MAC_MAX_RX_BUF_SIZE]
    __attribute__((aligned(16)));
#endif

mss_mac_cfg_t g_mac_config;

/*==============================================================================
 * Network configuration globals.
 */
extern void init_memory(void);

typedef struct aligned_tx_buf
{
    uint64_t aligner;
    uint8_t packet[MSS_MAC_MAX_PACKET_SIZE];
} ALIGNED_TX_BUF;

ALIGNED_TX_BUF tx_packet;
uint8_t tx_packet_data[60] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x08, 0x06, 0x00,
    0x01, 0x08, 0x00, 0x06, 0x04, 0x00, 0x01, 0xEC, 0x08, 0x6B, 0xE2, 0xCA, 0x17, 0xC0, 0xA8,
    0x80, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0, 0xA8, 0x80, 0xFC, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

uint8_t tx_pak_arp[128] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xFC, 0x00, 0x12, 0x34, 0x56, 0x08, 0x06, 0x00, 0x01,
    0x08, 0x00, 0x06, 0x04, 0x00, 0x01, 0xFC, 0x00, 0x12, 0x34, 0x56, 0x0A, 0x02, 0x02, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x02, 0x02, 0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static volatile uint64_t tx_count = 0;

volatile uint32_t g_crc = 0;      /* CRC pass through control */
volatile int g_loopback = 0;      /* Software loopback control */
volatile int g_phy_dump = 0;      /* PHY Register dump control */
volatile int g_tx_add_1 = 0;      /* Tx length adjustment control */
volatile int g_tx_adjust = 1;     /* Adjustment to packet length when enabled by 'n' */

static const char *speed_strings[7] = {
    "Autonegotiate",
    "10M Half Duplex",
    "10M Full Duplex",
    "100M Half Duplex",
    "100M Full Duplex",
    "1000M Half Duplex",
    "1000M Full Duplex"
};

/* Receive packet capture variables */
#define PACKET_IDLE  0
#define PACKET_ARMED 1
#define PACKET_DONE  2

#define PACKET_MAX   16384U
volatile int g_capture = PACKET_IDLE;
uint8_t g_packet_data[PACKET_MAX];

/* Pair of buffers and flags for user mode loopback */
#define PKT_STATE_FREE 0
#define PKT_STATE_RXED 1
#define PKT_STATE_SENT 2

volatile int g_user_loopback = 0;
uint8_t g_packet_data_0[PACKET_MAX];
uint8_t g_packet_data_1[PACKET_MAX];
volatile uint32_t g_packet_length_0 = 0;
volatile uint32_t g_packet_length_1 = 0;
volatile int g_packet_select = 0;
volatile int g_packet_state_0 = PKT_STATE_FREE;
volatile int g_packet_state_1 = PKT_STATE_FREE;
volatile int g_tx_loop_count = 0;
volatile int g_rx_dropped = 0;
volatile uint64_t g_launch_0 = 0;
volatile uint64_t g_launch_1 = 0;
volatile uint64_t g_done_0 = 0;
volatile uint64_t g_done_1 = 0;

volatile uint64_t g_tick_counter = 0;

volatile uint32_t g_packet_length = 0;
volatile int g_reload = PACKET_IDLE;

volatile uint64_t g_tx_retry = 0;
volatile int g_link_status = 0;

mss_mac_instance_t *g_test_mac = &g_mac0;

/**============================================================================
 * Transmit completion callback
 */
static void
packet_tx_complete_handler(void *this_mac,
                           uint32_t queue_no,
                           mss_mac_tx_desc_t *cdesc,
                           void *caller_info)
{
    (void)caller_info;
    (void)cdesc;
    (void)this_mac;
    (void)queue_no;

    tx_count++;
    if (g_user_loopback)
    {
        if (0 == g_packet_select)
        {
            g_done_0 = g_tick_counter;
            g_packet_state_0 = PKT_STATE_FREE;
            if (PKT_STATE_FREE != g_packet_state_1)
            {
                g_packet_select = 1;
            }
        }
        else
        {
            g_done_1 = g_tick_counter;
            g_packet_state_1 = PKT_STATE_FREE;
            if (PKT_STATE_FREE != g_packet_state_0)
            {
                g_packet_select = 0;
            }
        }

        g_tx_loop_count = 0;
    }
}

static volatile uint64_t rx_count = 0;
static volatile uint8_t *tx_loc = (volatile uint8_t *)0x08000000UL;

static void
copyby8(uint64_t *dest, uint64_t *source, uint32_t count)
{
    count = (count + 7U) / 8U;
    while (count--)
    {
        *dest++ = *source++;
    }
}

/**=============================================================================
 * Bottom-half of receive packet handler
 */
static void
mac_rx_callback(void *this_mac,
                uint32_t queue_no,
                uint8_t *p_rx_packet,
                uint32_t pckt_length,
                mss_mac_rx_desc_t *cdesc,
                void *caller_info)
{
    int32_t tx_status;
    uint64_t retry_start;

    (void)caller_info;
    (void)cdesc;
    (void)queue_no;

    if (g_user_loopback)
    {
        if (0 == g_packet_select)
        {
            if (PKT_STATE_FREE == g_packet_state_0)
            {
                copyby8((uint64_t *)g_packet_data_0, (uint64_t *)p_rx_packet, pckt_length);
                g_packet_state_0 = PKT_STATE_RXED;
                g_packet_length_0 = pckt_length;
            }
            else if (PKT_STATE_FREE == g_packet_state_1)
            {
                copyby8((uint64_t *)g_packet_data_1, (uint64_t *)p_rx_packet, pckt_length);
                g_packet_state_1 = PKT_STATE_RXED;
                g_packet_length_1 = pckt_length;
            }
            else
            {
                g_test_mac->mac_base->INT_DISABLE = GEM_RECEIVE_COMPLETE | GEM_RX_USED_BIT_READ;
                g_rx_dropped++;
            }
        }
        else
        {
            if (PKT_STATE_FREE == g_packet_state_1)
            {
                copyby8((uint64_t *)g_packet_data_1, (uint64_t *)p_rx_packet, pckt_length);
                g_packet_state_1 = PKT_STATE_RXED;
                g_packet_length_1 = pckt_length;
            }
            else if (PKT_STATE_FREE == g_packet_state_0)
            {
                copyby8((uint64_t *)g_packet_data_0, (uint64_t *)p_rx_packet, pckt_length);
                g_packet_state_0 = PKT_STATE_RXED;
                g_packet_length_0 = pckt_length;
            }
            else
            {
                g_test_mac->mac_base->INT_DISABLE = GEM_RECEIVE_COMPLETE | GEM_RX_USED_BIT_READ;
                g_rx_dropped++;
            }
        }
    }
    else
    {
        if (PACKET_ARMED == g_capture)
        {
            if (pckt_length > PACKET_MAX)
            {
                pckt_length = PACKET_MAX;
            }

            memcpy(g_packet_data, p_rx_packet, pckt_length);
            g_packet_length = pckt_length;
            g_capture = PACKET_DONE;
        }

        if (g_loopback)
        {
            retry_start = g_tx_retry;
            do
            {
                if (g_tx_add_1)
                {
                    tx_status = MSS_MAC_send_pkt((mss_mac_instance_t *)this_mac,
                                                 0U,
                                                 p_rx_packet,
                                                 (pckt_length + (uint32_t)g_tx_adjust) | g_crc,
                                                 (void *)0);
                }
                else
                {
                    tx_status = MSS_MAC_send_pkt((mss_mac_instance_t *)this_mac,
                                                 0U,
                                                 p_rx_packet,
                                                 pckt_length | g_crc,
                                                 (void *)0);
                }

                if (MSS_MAC_SUCCESS != tx_status)
                {
                    g_tx_retry++;
                    if (((mss_mac_instance_t *)this_mac)->mac_base->INT_STATUS &
                        GEM_TRANSMIT_COMPLETE)
                    {
                        tx_count++;
                        ((mss_mac_instance_t *)this_mac)->queue[0].nb_available_tx_desc =
                            MSS_MAC_TX_RING_SIZE;
                        ((mss_mac_instance_t *)this_mac)->mac_base->TRANSMIT_STATUS =
                            GEM_STAT_TRANSMIT_COMPLETE;
                        ((mss_mac_instance_t *)this_mac)->mac_base->INT_STATUS =
                            GEM_TRANSMIT_COMPLETE;
                    }
                }
            } while ((tx_status != MSS_MAC_SUCCESS) && ((g_tx_retry - retry_start) < 100U));
        }
    }

#if defined(MSS_MAC_UNH_TEST)
    MSS_MAC_receive_pkt_isr((mss_mac_instance_t *)this_mac);
#else
    MSS_MAC_receive_pkt((mss_mac_instance_t *)this_mac, 0U, p_rx_packet, 0, MSS_MAC_INT_ENABLE);
#endif
    rx_count++;
}

#if defined(MSS_MAC_USE_PHY_VSC8221) && MSS_MAC_USE_PHY_VSC8221
static void
vsc8221_set_link_speed_adapter(const void *v_this_mac, uint32_t speed_duplex_select)
{
    mss_mac_instance_t *this_mac = (mss_mac_instance_t *)(uintptr_t)v_this_mac;
    MSS_MAC_VSC8221_phy_set_link_speed(this_mac, speed_duplex_select, this_mac->speed_mode);
}
#endif
/**=============================================================================
 * Hardware MAC & PHY initialization
 */
static void
low_level_init(void)
{
    uint32_t count;


#if defined(MSS_MAC_USE_DDR)
    g_mac_rx_buffer = g_mss_mac_ddr_ptr;
    g_mss_mac_ddr_ptr += MSS_MAC_RX_RING_SIZE * MSS_MAC_MAX_RX_BUF_SIZE;
#endif

    MSS_MAC_cfg_struct_def_init(&g_mac_config);

    g_mac_config.speed_duplex_select = MSS_MAC_ANEG_ALL_SPEEDS;
    g_mac_config.mac_addr[0] = 0x00;
    g_mac_config.mac_addr[1] = 0xFC;
    g_mac_config.mac_addr[2] = 0x00;
    g_mac_config.mac_addr[3] = 0x12;
    g_mac_config.mac_addr[4] = 0x34;
#if (defined(MSS_MAC_DESIGN_BEAGLEV_FIRE_GEM0) && (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_BEAGLEV_FIRE_GEM0)) || \
    (defined(MSS_MAC_DESIGN_DISCOVERY_GEM0) && (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_DISCOVERY_GEM0))
    g_mac_config.mac_addr[5] = 0x58;
#else
    g_mac_config.mac_addr[5] = 0x56;
#endif

#if defined(MSS_MAC_DESIGN_DISCOVERY_GEM0) && (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_DISCOVERY_GEM0)
    g_test_mac = &g_mac0;
    g_mac_config.phy_addr = PHY_VSC8221_MDIO_ADDR;
    g_mac_config.phy_type = MSS_MAC_DEV_PHY_VSC8221;
    g_mac_config.phy_flags = PHY_VSC8221_EEPROM_INIT;
    g_mac_config.pcs_phy_addr = SGMII_MDIO_ADDR;
    g_mac_config.interface_type = TBI;
    g_mac_config.phy_autonegotiate = MSS_MAC_VSC8221_phy_autonegotiate;
    g_mac_config.phy_get_link_status = MSS_MAC_VSC8221_phy_get_link_status;
    g_mac_config.phy_init = MSS_MAC_VSC8221_phy_init;
    g_mac_config.phy_set_link_speed = vsc8221_set_link_speed_adapter;
#endif

#if defined(MSS_MAC_USE_PHY_VSC8662) && MSS_MAC_USE_PHY_VSC8662 && \
    ((MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_ICICLE_SGMII_GEM1) || \
     (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_ICICLE_SGMII_GEM0) || \
     (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_ICICLE_STD_GEM1) || \
     (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_ICICLE_STD_GEM0))
#if (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_ICICLE_SGMII_GEM0) || \
    (MSS_MAC_HW_PLATFORM == MSS_MAC_DESIGN_ICICLE_STD_GEM0)
    g_test_mac = &g_mac0;
#else
    g_test_mac = &g_mac1;
#endif
    g_mac_config.phy_addr = PHY_VSC8662_1_MDIO_ADDR;
    g_mac_config.phy_type = MSS_MAC_DEV_PHY_VSC8662;
    g_mac_config.pcs_phy_addr = SGMII_MDIO_ADDR;
    g_mac_config.interface_type = TBI;
    g_mac_config.phy_autonegotiate = MSS_MAC_VSC8662_phy_autonegotiate;
    g_mac_config.phy_get_link_status = MSS_MAC_VSC8662_phy_get_link_status;
    g_mac_config.phy_init = MSS_MAC_VSC8662_phy_init;
    g_mac_config.phy_set_link_speed = MSS_MAC_VSC8662_phy_set_link_speed;
#endif

    if (g_test_mac == &g_mac1)
    {
        g_mac_config.mac_addr[5] = 0x57;
    }

    MSS_MAC_init(g_test_mac, &g_mac_config);

    g_test_mac->mac_base->NETWORK_CONTROL &= ~GEM_ENABLE_TRANSMIT;
    g_test_mac->mac_base->TX_Q_SEG_ALLOC_Q0TO3 = 2U;
    g_test_mac->mac_base->NETWORK_CONTROL |= GEM_ENABLE_TRANSMIT;

    MSS_MAC_set_tx_callback(g_test_mac, 0U, packet_tx_complete_handler);
    MSS_MAC_set_rx_callback(g_test_mac, 0U, mac_rx_callback);

    for (count = 0U; count < MSS_MAC_RX_RING_SIZE; ++count)
    {
        mss_mac_rx_int_ctrl_t ctrl =
            (count != (MSS_MAC_RX_RING_SIZE - 1U)) ? MSS_MAC_INT_DISABLE : MSS_MAC_INT_ARM;
#if defined(MSS_MAC_USE_DDR)
        MSS_MAC_receive_pkt(g_test_mac,
                            0U,
                            g_mac_rx_buffer + (count * MSS_MAC_MAX_RX_BUF_SIZE),
                            0,
                            ctrl);
#else
        MSS_MAC_receive_pkt(g_test_mac, 0U, g_mac_rx_buffer[count], 0, ctrl);
#endif
    }
}

/*==============================================================================
 * Link status polling task & SysTick handler for Hart 1
 */
uint64_t link_status_timer = 0;

volatile uint8_t g_test_linkup = 0;
uint8_t g_test_fullduplex = 0;
mss_mac_speed_t g_test_speed = MSS_MAC_1000MBPS;

void prvLinkStatusTask(void);
void
prvLinkStatusTask(void)
{
    if (g_tick_counter >= link_status_timer)
    {
        g_test_linkup = MSS_MAC_get_link_status(g_test_mac, &g_test_speed, &g_test_fullduplex);
        link_status_timer = g_tick_counter + 250U;
    }
}

void SysTick_Handler_h1_IRQHandler(void);
void
SysTick_Handler_h1_IRQHandler(void)
{
    g_tick_counter += HART1_TICK_RATE_MS;
}

/*==============================================================================
 * Hart 1 entry point
 */
void u54_1(void);
void
u54_1(void)
{
    write_csr(mscratch, 0);
    write_csr(mcause, 0);
    write_csr(mepc, 0);

    PLIC_init();
    mac_task(0);

    while (1U)
    {
    }
}

/*==============================================================================
 * Help menu
 */
static void
print_help(void)
{
    char info_string[200];
    uint32_t temp_cutthru;
    volatile uint32_t *reg_ptr;
    volatile uint16_t phy_reg;
    volatile uint16_t drive = 0U;
    volatile uint16_t loopback = 0U;
    volatile uint32_t temp_net_config;

    if (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type)
    {
        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0001U);

        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 17U);
        drive = (phy_reg & 0x001CU) >> 2;

        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 19U);
        loopback = (phy_reg & 0x00E0U) >> 5;

        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0000U);
    }

    if (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)
    {
        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0001U);

        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 17U);
        drive = (phy_reg & 0x001CU) >> 2;

        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0000U);

        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1);
        if (phy_reg & (1U << 3))
        {
            loopback = 4U;
        }
        else
        {
            phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR);
            if (phy_reg & (1U << 14))
            {
                loopback = 5U;
            }
            else
            {
                phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2);
                if (phy_reg & (1U << 0))
                {
                    loopback = 6U;
                }
                else
                {
                    loopback = 0U;
                }
            }
        }
    }

    if (g_test_mac == &g_mac0)
    {
        reg_ptr = &CFG_DDR_SGMII_PHY->CH0_CNTL.CH0_CNTL;
    }
    else
    {
        reg_ptr = &CFG_DDR_SGMII_PHY->CH1_CNTL.CH1_CNTL;
    }

    PRINT_STRING("The following single key commands are accepted:\n\r\n\r");
    PRINT_STRING("a - Initiate a PHY Media autonegotiation cycle\n\r");

    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        PRINT_STRING("A - Initiate a PHY SGMII autonegotiation cycle\n\r");
    }

    sprintf(info_string,
            "b - Toggle HW Loopback mode ---------------(%s)\n\r",
            0U != (g_test_mac->mac_base->NETWORK_CONTROL & GEM_LOOPBACK_LOCAL) ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    sprintf(info_string,
            "B - Toggle broadcast RX mode --------------(%s)\n\r",
            0U != (g_test_mac->mac_base->NETWORK_CONFIG & GEM_NO_BROADCAST) ? "disabled" : "enabled");
    PRINT_STRING(info_string);
    PRINT_STRING("c - Capture and dump next packet\n\r");

    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        PRINT_STRING("C - Reset SGMII CDR\n\r");
    }

    temp_cutthru = MSS_MAC_get_tx_cutthru(g_test_mac);
    sprintf(info_string,
            "d - Toggle TX Cutthru ---------------------(%s)\n\r",
            temp_cutthru ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    temp_cutthru = MSS_MAC_get_rx_cutthru(g_test_mac);
    sprintf(info_string,
            "D - Toggle RX Cutthru ---------------------(%s)\n\r",
            temp_cutthru ? "enabled" : "disabled");
    PRINT_STRING(info_string);
#if defined(TARGET_G5_SOC)
    PRINT_STRING("e - Display various registers\n\r");
    PRINT_STRING("f - Display system clock frequencies\n\r");
    if (MSS_MAC_DEV_PHY_VSC8221 != g_test_mac->phy_type)
    {
        PRINT_STRING("g - Display MSS GPIO 2 input values\n\r");
    }
#endif
    PRINT_STRING("h - Display this help information\n\r");
    PRINT_STRING("i - Increment all GEM stats counter registers\n\r");
    sprintf(info_string,
            "j - Toggle Jumbo Packet Mode---------------(%s)\n\r",
            0U != (g_test_mac->mac_base->NETWORK_CONFIG & GEM_JUMBO_FRAMES) ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    sprintf(info_string,
            "k - Toggle capture re-trigger mode --------(%s)\n\r",
            g_reload ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    sprintf(info_string,
            "l - Toggle SW Loopback mode ---------------(%s)\n\r",
            g_loopback ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        sprintf(info_string,
                "L - Toggle SGMII Link Status display mode--(%s)\n\r",
                g_link_status ? "enabled" : "disabled");
        PRINT_STRING(info_string);
    }
    if (MSS_MAC_DEV_PHY_VSC8221 != g_test_mac->phy_type)
    {
        PRINT_STRING("m - TX scan - halt on AMBA error\n\r");
        PRINT_STRING("M - TX scan - halt on no AMBA error\n\r");
    }
    sprintf(info_string,
            "n - Toggle TX response length adjust mode -(%s)\n\r",
            g_tx_add_1 ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        sprintf(info_string,
                "o - Cycle through TX ODT settings ---------(%d)\n\r",
                (int)((*reg_ptr >> 8) & 0x0000000FUL));
        PRINT_STRING(info_string);
        sprintf(info_string,
                "O - Cycle through RX ODT settings ---------(%d)\n\r",
                (int)((*reg_ptr >> 24) & 0x0000000FUL));
        PRINT_STRING(info_string);
    }
    sprintf(info_string,
            "p - Toggle promiscuous receive mode -------(%s)\n\r",
            0U != (g_test_mac->mac_base->NETWORK_CONFIG & GEM_COPY_ALL_FRAMES) ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    if (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type)
    {
        PRINT_STRING("P - Select PHY SGMII Loopback mode --------(");
        if (0U == loopback)      { PRINT_STRING("Disabled)\n\r"); }
        else if (4U == loopback) { PRINT_STRING("PAD loopback)\n\r"); }
        else if (5U == loopback) { PRINT_STRING("Serial loopback)\n\r"); }
        else if (6U == loopback) { PRINT_STRING("Parallel loopback)\n\r"); }
        else if (7U == loopback) { PRINT_STRING("Recovered clock transmission mode)\n\r"); }
    }
    if (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)
    {
        PRINT_STRING("P - Select PHY SGMII Loopback mode --------(");
        if (0U == loopback)      { PRINT_STRING("Disabled)\n\r"); }
        else if (4U == loopback) { PRINT_STRING("Far-End loopback)\n\r"); }
        else if (5U == loopback) { PRINT_STRING("Near-End loopback)\n\r"); }
        else if (6U == loopback) { PRINT_STRING("Connector loopback)\n\r"); }
        else if (7U == loopback) { PRINT_STRING("Recovered clock transmission mode)\n\r"); }
    }
    PRINT_STRING("q - Enter user mode loopback test\n\r");
    PRINT_STRING("r - Reset statistics counts\n\r");
    PRINT_STRING("s - Show statistics\n\r");
    PRINT_STRING("S - Initiate a MAC SGMII autonegotiation cycle\n\r");
    PRINT_STRING("t - Transmit sample ARP packet\n\r");
    PRINT_STRING("T - Transmit sample ARP packet - 60+ bytes 0x00 padded\n\r");
    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        temp_net_config = g_test_mac->mac_base->NETWORK_CONFIG;
        PRINT_STRING("u - Toggle PCS enable ---------------------(");
        PRINT_STRING((temp_net_config & GEM_PCS_SELECT) ? "enabled)\r\n" : "disabled)\r\n");

        PRINT_STRING("U - Toggle SGMII mode ---------------------(");
        PRINT_STRING((temp_net_config & GEM_SGMII_MODE_ENABLE) ? "enabled)\r\n" : "disabled)\r\n");

        temp_net_config = g_test_mac->mac_base->PCS_CONTROL;
        PRINT_STRING("v - Toggle PCS loopback--------------------(");
        PRINT_STRING((temp_net_config & GEM_LOOPBACK_MODE) ? "enabled)\r\n" : "disabled)\r\n");

        PRINT_STRING("V - Toggle PCS autonegotiation-------------(");
        PRINT_STRING((temp_net_config & GEM_ENABLE_AUTO_NEG) ? "enabled)\r\n" : "disabled)\r\n");
    }

    PRINT_STRING("w - Transmit LIM as packets - no length fixup\r\n");
    PRINT_STRING("W - Transmit LIM as packets - length fixup\r\n");
    sprintf(info_string,
            "x - Toggle PHY register dump mode ---------(%s)\n\r",
            g_phy_dump ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    PRINT_STRING("X - Transmit 10 packets in single burst\r\n");
    PRINT_STRING("y - Transmit LIM as 1518 byte packets for 10 minutes\r\n");
    PRINT_STRING("Y - Transmit LIM as 64 byte packets for 10 minutes\r\n");
    sprintf(info_string,
            "z - Toggle FCS passthrough mode -----------(%s)\n\r",
            g_crc ? "enabled" : "disabled");
    PRINT_STRING(info_string);
    PRINT_STRING("' - Transmit Pause Frame\n\r");
    PRINT_STRING(", - Transmit Zero Quantum Pause Frame\n\r");
    PRINT_STRING(". - Transmit Priority Based Pause Frame\n\r");
    sprintf(info_string, "+/- Increment/Decrement length adjust -----(%d)\n\r", g_tx_adjust);
    PRINT_STRING(info_string);
    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        sprintf(info_string,
                "#/~ Increment/Decrement TX drive strength -(%d)\n\r",
                (int)((*reg_ptr >> 4) & 0x0000000FUL));
        PRINT_STRING(info_string);
        sprintf(info_string, ">/< Inc/Dec PHY SGMII drive strength ------(%d)\n\r", (int)drive);
        PRINT_STRING(info_string);
        sprintf(info_string,
                "]/[ Inc/Dec PHY SGMII drive offset --------(%d)\n\r",
                (int)((*reg_ptr >> 2) & 0x00000003UL));
        PRINT_STRING(info_string);
    }
    if ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8541 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8575 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        PRINT_STRING("( - Display PHY register value (PPrr decimal)\n\r");
        PRINT_STRING(") - Edit PHY register value (PPrr decimal)\n\r");
    }
    PRINT_STRING("2/3/4/5/6/7/8 select speed mode of Autonegotiate,\n\r");
    PRINT_STRING("    10M HDX, 10M FDX, 100M HDX, 100M FDX,\n\r");
    PRINT_STRING("    1000M HDX and 1000M FDX respectively   (");
    PRINT_STRING(speed_strings[(g_test_mac->speed_mode < 7) ? g_test_mac->speed_mode : 0]);
    PRINT_STRING(")\n\r");
}

/*==============================================================================
 * Statistics storage and dump
 */
static uint32_t stats[MSS_MAC_LAST_STAT];
static uint64_t copper_rx_good = 0;
static uint64_t phy_rx_err = 0;
static uint64_t phy_false_carrier = 0;
static uint64_t phy_link_disconnect = 0;
#if defined(TARGET_G5_SOC) && defined(MSS_MAC_USE_PHY_VSC8575) && \
    (MSS_MAC_USE_PHY_VSC8575 || MSS_MAC_USE_PHY_VSC8575_LITE)
static uint64_t mac_rx_good = 0;
static uint64_t mac_rx_err = 0;
static uint64_t mac_tx_good = 0;
static uint64_t mac_tx_err = 0;
#endif

void stats_dump(void);
void
stats_dump(void)
{
    char info_string[200];
    mss_mac_stat_t count;

    if (g_phy_dump)
    {
#if defined(TARGET_G5_SOC)
#if defined(MSS_MAC_USE_PHY_VSC8575) && (MSS_MAC_USE_PHY_VSC8575 || MSS_MAC_USE_PHY_VSC8575_LITE)
        if (MSS_MAC_DEV_PHY_VSC8575 == g_test_mac->phy_type)
        {
            dump_vsc8575_regs(g_test_mac);
            copper_rx_good += VSC8575_reg_1[2] & 0x7FFFU;
            phy_rx_err += VSC8575_reg_0[19];
            phy_false_carrier += VSC8575_reg_0[20];
            phy_link_disconnect += VSC8575_reg_0[21];

            mac_rx_good += VSC8575_reg_3[16] & 0x3FFFU;
            mac_rx_err += VSC8575_reg_3[17] & 0x00FFU;
            mac_tx_good += VSC8575_reg_3[18] & 0x3FFFU;
            mac_tx_err += VSC8575_reg_3[19] & 0x00FFU;
        }
#endif

#if defined(MSS_MAC_USE_PHY_DP83867) && MSS_MAC_USE_PHY_DP83867
        if (MSS_MAC_DEV_PHY_DP83867 == g_test_mac->phy_type)
        {
            dump_ti_regs(g_test_mac);
        }
#endif

#if defined(MSS_MAC_USE_PHY_VSC8541) && MSS_MAC_USE_PHY_VSC8541
        if (MSS_MAC_DEV_PHY_VSC8541 == g_test_mac->phy_type)
        {
            dump_vsc8541_regs(g_test_mac);
            copper_rx_good += VSC8541_reg_1[2] & 0x7FFFU;
            phy_rx_err += VSC8541_reg_0[19];
            phy_false_carrier += VSC8541_reg_0[20];
            phy_link_disconnect += VSC8541_reg_0[21];
        }
#endif

#if defined(MSS_MAC_USE_PHY_VSC8662) && MSS_MAC_USE_PHY_VSC8662
        if (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type)
        {
            dump_vsc8662_regs(g_test_mac);
            copper_rx_good += VSC8662_reg_1[2] & 0x7FFFU;
            phy_rx_err += VSC8662_reg_0[19];
            phy_false_carrier += VSC8662_reg_0[20];
            phy_link_disconnect += VSC8662_reg_0[21];
        }
#endif

#if defined(MSS_MAC_USE_PHY_VSC8221) && MSS_MAC_USE_PHY_VSC8221
        if (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)
        {
            dump_vsc8221_regs(g_test_mac);
            copper_rx_good += VSC8221_reg_1[2] & 0x7FFFU;
            phy_rx_err += VSC8221_reg_0[19];
            phy_false_carrier += VSC8221_reg_0[20];
            phy_link_disconnect += VSC8221_reg_0[21];
        }
#endif
#endif /* defined(TARGET_G5_SOC) */
    }

#if defined(TARGET_G5_SOC)
#if defined(MSS_MAC_USE_PHY_VSC8575) && (MSS_MAC_USE_PHY_VSC8575 || MSS_MAC_USE_PHY_VSC8575_LITE)
    if (MSS_MAC_DEV_PHY_VSC8575 == g_test_mac->phy_type)
    {
        PRINT_STRING("PHY Statistics\n\r");
        sprintf(info_string, "PHY CU RX GOOD          %10lu  ", (unsigned long)copper_rx_good);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY CU RX ERRORS        %10lu\n\r", (unsigned long)phy_rx_err);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY MAC RX GOOD         %10lu  ", (unsigned long)mac_rx_good);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY MAC RX ERRORS       %10lu\n\r", (unsigned long)mac_rx_err);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY MAC TX GOOD         %10lu  ", (unsigned long)mac_tx_good);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY MAC TX ERRORS       %10lu\n\r", (unsigned long)mac_tx_err);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY FALSE CARRIER ERR   %10lu  ", (unsigned long)phy_false_carrier);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY LINK DISCONNECTS    %10lu\n\r\n\r", (unsigned long)phy_link_disconnect);
        PRINT_STRING(info_string);
    }
#endif

    if ((MSS_MAC_DEV_PHY_VSC8541 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
        (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
    {
        PRINT_STRING("PHY Statistics\n\r");
        sprintf(info_string, "PHY CU RX GOOD          %10lu  ", (unsigned long)copper_rx_good);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY CU RX ERRORS        %10lu\n\r", (unsigned long)phy_rx_err);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY FALSE CARRIER ERR   %10lu  ", (unsigned long)phy_false_carrier);
        PRINT_STRING(info_string);
        sprintf(info_string, "PHY LINK DISCONNECTS    %10lu\n\r\n\r", (unsigned long)phy_link_disconnect);
        PRINT_STRING(info_string);
    }
#endif /* defined(TARGET_G5_SOC) */

    for (count = MSS_MAC_TX_OCTETS_LOW; count != MSS_MAC_LAST_STAT; count++)
    {
        stats[count] += MSS_MAC_read_stat(g_test_mac, count);
    }

    PRINT_STRING("GEM Statistics\n\r");

    sprintf(info_string, "TX_OCTETS_LOW           %10lu  ", (unsigned long)stats[MSS_MAC_TX_OCTETS_LOW]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_OCTETS_HIGH          %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_OCTETS_HIGH]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_FRAMES_OK            %10lu  ", (unsigned long)stats[MSS_MAC_TX_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_BCAST_FRAMES_OK      %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_BCAST_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_MCAST_FRAMES_OK      %10lu  ", (unsigned long)stats[MSS_MAC_TX_MCAST_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_PAUSE_FRAMES_OK      %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_PAUSE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_64_BYTE_FRAMES_OK    %10lu  ", (unsigned long)stats[MSS_MAC_TX_64_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_65_BYTE_FRAMES_OK    %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_65_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_128_BYTE_FRAMES_OK   %10lu  ", (unsigned long)stats[MSS_MAC_TX_128_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_256_BYTE_FRAMES_OK   %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_256_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_512_BYTE_FRAMES_OK   %10lu  ", (unsigned long)stats[MSS_MAC_TX_512_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_1024_BYTE_FRAMES_OK  %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_1024_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_1519_BYTE_FRAMES_OK  %10lu  ", (unsigned long)stats[MSS_MAC_TX_1519_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_UNDERRUNS            %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_UNDERRUNS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_SINGLE_COLLISIONS    %10lu  ", (unsigned long)stats[MSS_MAC_TX_SINGLE_COLLISIONS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_MULTIPLE_COLLISIONS  %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_MULTIPLE_COLLISIONS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_EXCESSIVE_COLLISIONS %10lu  ", (unsigned long)stats[MSS_MAC_TX_EXCESSIVE_COLLISIONS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_LATE_COLLISIONS      %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_LATE_COLLISIONS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_DEFERRED_FRAMES      %10lu  ", (unsigned long)stats[MSS_MAC_TX_DEFERRED_FRAMES]);
    PRINT_STRING(info_string);
    sprintf(info_string, "TX_CRS_ERRORS           %10lu\n\r", (unsigned long)stats[MSS_MAC_TX_CRS_ERRORS]);
    PRINT_STRING(info_string);

    sprintf(info_string, "RX_OCTETS_LOW           %10lu  ", (unsigned long)stats[MSS_MAC_RX_OCTETS_LOW]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_OCTETS_HIGH          %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_OCTETS_HIGH]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_FRAMES_OK            %10lu  ", (unsigned long)stats[MSS_MAC_RX_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_BCAST_FRAMES_OK      %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_BCAST_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_MCAST_FRAMES_OK      %10lu  ", (unsigned long)stats[MSS_MAC_RX_MCAST_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_PAUSE_FRAMES_OK      %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_PAUSE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_64_BYTE_FRAMES_OK    %10lu  ", (unsigned long)stats[MSS_MAC_RX_64_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_65_BYTE_FRAMES_OK    %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_65_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_128_BYTE_FRAMES_OK   %10lu  ", (unsigned long)stats[MSS_MAC_RX_128_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_256_BYTE_FRAMES_OK   %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_256_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_512_BYTE_FRAMES_OK   %10lu  ", (unsigned long)stats[MSS_MAC_RX_512_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_1024_BYTE_FRAMES_OK  %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_1024_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_1519_BYTE_FRAMES_OK  %10lu  ", (unsigned long)stats[MSS_MAC_RX_1519_BYTE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_UNDERSIZE_FRAMES_OK  %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_UNDERSIZE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_OVERSIZE_FRAMES_OK   %10lu  ", (unsigned long)stats[MSS_MAC_RX_OVERSIZE_FRAMES_OK]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_JABBERS              %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_JABBERS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_FCS_ERRORS           %10lu  ", (unsigned long)stats[MSS_MAC_RX_FCS_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_LENGTH_ERRORS        %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_LENGTH_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_SYMBOL_ERRORS        %10lu  ", (unsigned long)stats[MSS_MAC_RX_SYMBOL_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_ALIGNMENT_ERRORS     %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_ALIGNMENT_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_RESOURCE_ERRORS      %10lu  ", (unsigned long)stats[MSS_MAC_RX_RESOURCE_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_OVERRUNS             %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_OVERRUNS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_IP_CHECKSUM_ERRORS   %10lu  ", (unsigned long)stats[MSS_MAC_RX_IP_CHECKSUM_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_TCP_CHECKSUM_ERRORS  %10lu\n\r", (unsigned long)stats[MSS_MAC_RX_TCP_CHECKSUM_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_UDP_CHECKSUM_ERRORS  %10lu  ", (unsigned long)stats[MSS_MAC_RX_UDP_CHECKSUM_ERRORS]);
    PRINT_STRING(info_string);
    sprintf(info_string, "RX_AUTO_FLUSHED_PACKETS %10lu\n\r\n\r", (unsigned long)stats[MSS_MAC_RX_AUTO_FLUSHED_PACKETS]);
    PRINT_STRING(info_string);
}

/*==============================================================================
 * Packet hex dump
 */
void packet_dump(void);
void
packet_dump(void)
{
    char info_string[200];
    int dump_address = 0;
    int count;
    char temp_string[10];

    g_capture = PACKET_IDLE;

    sprintf(info_string, "%lu byte packet captured\n\r", (unsigned long)g_packet_length);
    PRINT_STRING(info_string);

    while ((g_packet_length - (uint32_t)dump_address) >= 16U)
    {
        sprintf(info_string, "%04X ", dump_address);
        for (count = 0; count < 16; count++)
        {
            sprintf(temp_string, "%02X ", (int)g_packet_data[dump_address + count] & 255);
            strcat(info_string, temp_string);
        }

        for (count = 0; count < 16; count++)
        {
            if ((g_packet_data[dump_address + count] >= 32U) &&
                (g_packet_data[dump_address + count] < 127U))
            {
                strncat(info_string, (char *)&g_packet_data[dump_address + count], 1);
            }
            else
            {
                strcat(info_string, ".");
            }
        }

        strcat(info_string, "\n\r");
        PRINT_STRING(info_string);
        dump_address += 16;
    }

    if ((g_packet_length - (uint32_t)dump_address) > 0U)
    {
        sprintf(info_string, "%04X ", dump_address);
        for (count = 0; count < ((int)g_packet_length - dump_address); count++)
        {
            sprintf(temp_string, "%02X ", (int)g_packet_data[dump_address + count] & 255);
            strcat(info_string, temp_string);
        }

        strncat(info_string,
                "                                                ",
                (size_t)((16 - count) * 3));
        for (count = 0; count < ((int)g_packet_length - dump_address); count++)
        {
            if ((g_packet_data[dump_address + count] >= 32U) &&
                (g_packet_data[dump_address + count] < 127U))
            {
                strncat(info_string, (char *)&g_packet_data[dump_address + count], 1);
            }
            else
            {
                strcat(info_string, ".");
            }
        }
        strcat(info_string, "\n\r");
        PRINT_STRING(info_string);
    }

    if (g_reload)
    {
        g_capture = g_reload;
    }
}

/*==============================================================================
 * Clock frequency monitor display
 */
void display_clocks(void);
void
display_clocks(void)
{
    char info_string[200];
    uint32_t count0 = 0U;
    cfmChannelMode chMode;

    memset(&chMode, 0, sizeof(chMode));
    PRINT_STRING("\n\rSystem Clock Frequencies:\n\r");

    MSS_CLF_clk_configuration(0x1, 1, 0, 0x0, 0x1);
    CFM_REG->clkselReg &= ~(0x1U << CFM_CLK_MONSEL_SHIFT);
    MSS_CFM_runtime_register(0x2710U);
    chMode.channel0 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_0, &count0))
        ;
    sprintf(info_string, "CPU clock         = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    MSS_CFM_runtime_register(10000U);
    chMode.channel0 = 0;
    chMode.channel1 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_1, &count0))
        ;
    sprintf(info_string, "AXI clock         = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel1 = 0;
    chMode.channel2 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_2, &count0))
        ;
    sprintf(info_string, "AHB clock         = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel2 = 0;
    chMode.channel3 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_3, &count0))
        ;
    sprintf(info_string, "Reference clock   = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel3 = 0;
    chMode.channel4 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_4, &count0))
        ;
    sprintf(info_string, "DFI clock         = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    MSS_CLF_clk_configuration(0x2, 1, 0, 0x0, 0x1);
    chMode.channel0 = 1;
    chMode.channel4 = 0;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_0, &count0))
        ;
    sprintf(info_string, "MAC TX clock      = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel0 = 0;
    chMode.channel1 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_1, &count0))
        ;
    sprintf(info_string, "MAC TSU clock     = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel1 = 0;
    chMode.channel2 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_2, &count0))
        ;
    sprintf(info_string, "MAC0 RX clock     = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel2 = 0;
    chMode.channel3 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_3, &count0))
        ;
    sprintf(info_string, "MAC1 RX clock     = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);

    chMode.channel3 = 0;
    chMode.channel4 = 1;
    MSS_CFM_channel_mode(chMode);
    MSS_CFM_control_start();
    while (ERROR_INVALID_CFM_BUSY == MSS_CFM_get_count(CFM_COUNT_4, &count0))
        ;
    sprintf(info_string, "SGMII CLK C OUT   = %uHz\n\r", (unsigned int)(count0 * 12500U));
    PRINT_STRING(info_string);
}

/*==============================================================================
 * Main interactive Ethernet MAC test task
 */
void
mac_task(void *pvParameters)
{
    static uint32_t add_on = 0;
    static uint16_t vsc8221_loopback = 0U;
    char info_string[200];
    uint8_t rx_buff[1];
    size_t rx_size = 0;

    (void)pvParameters;

    (void)mss_config_clk_rst(MSS_PERIPH_MMUART1, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_MAC0, (uint8_t)1, PERIPHERAL_ON);
    (void)mss_config_clk_rst(MSS_PERIPH_MAC1, (uint8_t)1, PERIPHERAL_ON);

#if (IMAGE_LOADED_BY_BOOTLOADER == 0)
    SYSREG->SOFT_RESET_CR = 0U;
    SYSREG->SUBBLK_CLOCK_CR = 0xFFFFFFFFUL;
#endif

    SysTick_Config();

    MSS_UART_init(DEMO_UART,
                  MSS_UART_115200_BAUD,
                  MSS_UART_DATA_8_BITS | MSS_UART_NO_PARITY | MSS_UART_ONE_STOP_BIT);

    PRINT_STRING("\n\rPIC64GX MSS Ethernet MAC Test program\n\r");
    PRINT_STRING("Press 'h' for command menu.\n\r");
    __enable_irq();

    low_level_init();
    display_clocks();

    while (1)
    {
        prvLinkStatusTask();

        if (PACKET_DONE == g_capture)
        {
            packet_dump();
        }

        if (g_link_status)
        {
            volatile uint16_t reg = 0U;
            if (TBI == g_test_mac->interface_type)
            {
                reg = (uint16_t)g_test_mac->mac_base->PCS_STATUS;
            }
            if (GMII_SGMII == g_test_mac->interface_type)
            {
                reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 1U);
            }
            PRINT_STRING((reg & 4U) ? "+" : "-");
        }

        rx_size = MSS_UART_get_rx(DEMO_UART, rx_buff, sizeof(rx_buff));
        if (rx_size > 0U)
        {
            if (rx_buff[0] == 'a')
            {
                PRINT_STRING("Starting autonegotiation\n\r");
                g_test_mac->phy_autonegotiate(g_test_mac);
                PRINT_STRING("Finished autonegotiation\n\r");
            }
            else if ((rx_buff[0] == 'A') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                PRINT_STRING("Starting SGMII autonegotiation\n\r");
#if defined(MSS_MAC_USE_PHY_VSC8221) && MSS_MAC_USE_PHY_VSC8221
                if (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)
                {
                    MSS_MAC_VSC8221_mac_autonegotiate(g_test_mac);
                }
#endif
                PRINT_STRING("Finished autonegotiation\n\r");
            }
            else if (rx_buff[0] == 'b')
            {
                if (0U == (g_test_mac->mac_base->NETWORK_CONTROL & GEM_LOOPBACK_LOCAL))
                {
                    PRINT_STRING("Hardware loopback enabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONTROL &=
                        (uint32_t)(~(GEM_ENABLE_TRANSMIT | GEM_ENABLE_RECEIVE));
                    g_test_mac->mac_base->NETWORK_CONTROL |= GEM_LOOPBACK_LOCAL | GEM_LOOPBACK;
                    g_test_mac->mac_base->NETWORK_CONTROL |=
                        GEM_ENABLE_TRANSMIT | GEM_ENABLE_RECEIVE;
                }
                else
                {
                    PRINT_STRING("Hardware loopback disabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONTROL &=
                        (uint32_t)(~(GEM_ENABLE_TRANSMIT | GEM_ENABLE_RECEIVE));
                    g_test_mac->mac_base->NETWORK_CONTROL &=
                        (uint32_t)(~(GEM_LOOPBACK_LOCAL | GEM_LOOPBACK));
                    g_test_mac->mac_base->NETWORK_CONTROL |=
                        GEM_ENABLE_TRANSMIT | GEM_ENABLE_RECEIVE;
                }
            }
            else if (rx_buff[0] == 'B')
            {
                if (0U == (g_test_mac->mac_base->NETWORK_CONFIG & GEM_NO_BROADCAST))
                {
                    PRINT_STRING("Broadcast reception disabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONFIG |= GEM_NO_BROADCAST;
                }
                else
                {
                    PRINT_STRING("Broadcast reception enabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_NO_BROADCAST);
                }
            }
            else if (rx_buff[0] == 'c')
            {
                PRINT_STRING("Packet capture armed\n\r");
                g_capture = PACKET_ARMED;
                if (g_reload)
                {
                    g_reload = PACKET_ARMED;
                }
            }
            else if (rx_buff[0] == 'C')
            {
                PRINT_STRING("Resetting CDR\n\r");
                CFG_DDR_SGMII_PHY->SGMII_MODE.SGMII_MODE &= 0xFFFF3FFFUL;
                CFG_DDR_SGMII_PHY->SGMII_MODE.SGMII_MODE |= 0x0000C000UL;
            }
            else if (rx_buff[0] == 'd')
            {
                uint32_t temp_cutthru = MSS_MAC_get_tx_cutthru(g_test_mac);
                if (0U == temp_cutthru)
                {
                    PRINT_STRING("TX Cutthru enabled\n\r");
                    MSS_MAC_set_tx_cutthru(g_test_mac, 0x80000180UL);
                }
                else
                {
                    PRINT_STRING("TX Cutthru disabled\n\r");
                    MSS_MAC_set_tx_cutthru(g_test_mac, 0U);
                }
            }
            else if (rx_buff[0] == 'D')
            {
                uint32_t temp_cutthru = MSS_MAC_get_rx_cutthru(g_test_mac);
                if (0U == temp_cutthru)
                {
                    PRINT_STRING("RX Cutthru enabled\n\r");
                    MSS_MAC_set_rx_cutthru(g_test_mac, 0x20UL);
                }
                else
                {
                    PRINT_STRING("RX Cutthru disabled\n\r");
                    MSS_MAC_set_rx_cutthru(g_test_mac, 0U);
                }
            }
            else if (rx_buff[0] == 'e')
            {
                if ((MSS_MAC_DEV_PHY_RTL8211 == g_test_mac->phy_type) ||
                    (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                    (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type))
                {
                    PRINT_STRING("SGMII Info\n\r");
                    sprintf(info_string, "SOFT RESET DDR PHY = %08X  ",
                            (unsigned int)CFG_DDR_SGMII_PHY->SOFT_RESET_DDR_PHY.SOFT_RESET_DDR_PHY);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "BANK STATUS        = %08X\n\r",
                            (unsigned int)CFG_DDR_SGMII_PHY->BANK_STATUS.BANK_STATUS);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "SOFT RESET SGMII   = %08X  ",
                            (unsigned int)CFG_DDR_SGMII_PHY->SOFT_RESET_SGMII.SOFT_RESET_SGMII);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "SGMII MODE         = %08X\n\r",
                            (unsigned int)CFG_DDR_SGMII_PHY->SGMII_MODE.SGMII_MODE);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "SGMII PLL CNTL     = %08X  ",
                            (unsigned int)CFG_DDR_SGMII_PHY->PLL_CNTL.PLL_CNTL);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "SGMII CH0 CNTL     = %08X\n\r",
                            (unsigned int)CFG_DDR_SGMII_PHY->CH0_CNTL.CH0_CNTL);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "SGMII CH1 CNTL     = %08X  ",
                            (unsigned int)CFG_DDR_SGMII_PHY->CH1_CNTL.CH1_CNTL);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "SGMII RECAL CNTL   = %08X\n\r",
                            (unsigned int)CFG_DDR_SGMII_PHY->RECAL_CNTL.RECAL_CNTL);
                    PRINT_STRING(info_string);

                    PRINT_STRING("\n\rMAC PCS Info\n\r");
                    sprintf(info_string, "PCS CONTROL        = %08X\n\r",
                            (unsigned int)g_test_mac->mac_base->PCS_CONTROL);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "PCS STATUS         = %08X  ",
                            (unsigned int)g_test_mac->mac_base->PCS_STATUS);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "PCS AN ADV         = %08X\n\r",
                            (unsigned int)g_test_mac->mac_base->PCS_AN_ADV);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "PCS AN LP Base     = %08X  ",
                            (unsigned int)g_test_mac->mac_base->PCS_AN_LP_BASE);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "PCS AN EX Stat     = %08X\n\r",
                            (unsigned int)g_test_mac->mac_base->PCS_AN_EXT_STATUS);
                    PRINT_STRING(info_string);
                }

#if defined(MSS_MAC_USE_PHY_RTL8211) && MSS_MAC_USE_PHY_RTL8211
                if (MSS_MAC_DEV_PHY_RTL8211 == g_test_mac->phy_type)
                {
                    PRINT_STRING("\n\rRTL8211 Ethernet PHY SGMII Info\n\r");
                    dump_rtl_regs(g_test_mac);
                    sprintf(info_string, "PCS Control 1      = %08X\n\r", (unsigned int)RTL_reg_2[0]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "PCS Status 1       = %08X\n\r", (unsigned int)RTL_reg_2[1]);
                    PRINT_STRING(info_string);
                }
#endif

#if defined(MSS_MAC_USE_PHY_VSC8221) && MSS_MAC_USE_PHY_VSC8221
                if (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)
                {
                    PRINT_STRING("\n\rVSC8221 Ethernet PHY Media Info\n\r");
                    dump_vsc8221_regs(g_test_mac);
                    sprintf(info_string, "Media control      = %08X\n\r", (unsigned int)VSC8221_reg_0[0]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "Media status       = %08X\n\r", (unsigned int)VSC8221_reg_0[1]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "1000Base-T control = %08X\n\r", (unsigned int)VSC8221_reg_0[9]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "1000Base-T status  = %08X\n\r", (unsigned int)VSC8221_reg_0[10]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "Aux control/status = %08X\n\r", (unsigned int)VSC8221_reg_0[28]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "AN Advertisement   = %08X\n\r", (unsigned int)VSC8221_reg_0[4]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "AN LP Ability      = %08X\n\r", (unsigned int)VSC8221_reg_0[5]);
                    PRINT_STRING(info_string);
                }
#endif

#if defined(MSS_MAC_USE_PHY_VSC8662) && MSS_MAC_USE_PHY_VSC8662
                if (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type)
                {
                    PRINT_STRING("\n\rVSC8662 Ethernet PHY Media Info\n\r");
                    dump_vsc8662_regs(g_test_mac);
                    sprintf(info_string, "Media control      = %08X\n\r", (unsigned int)VSC8662_reg_0[0]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "Media status       = %08X\n\r", (unsigned int)VSC8662_reg_0[1]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "1000Base-T control = %08X\n\r", (unsigned int)VSC8662_reg_0[9]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "1000Base-T status  = %08X\n\r", (unsigned int)VSC8662_reg_0[10]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "Aux control/status = %08X\n\r", (unsigned int)VSC8662_reg_0[28]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "AN Advertisement   = %08X\n\r", (unsigned int)VSC8662_reg_0[4]);
                    PRINT_STRING(info_string);
                    sprintf(info_string, "AN LP Ability      = %08X\n\r", (unsigned int)VSC8662_reg_0[5]);
                    PRINT_STRING(info_string);
                }
#endif
            }
            else if (rx_buff[0] == 'f')
            {
                display_clocks();
            }
            else if (rx_buff[0] == 'h')
            {
                print_help();
            }
            else if (rx_buff[0] == 'i')
            {
                PRINT_STRING("Incrementing stats counters\n\r");
                g_test_mac->mac_base->NETWORK_CONTROL |= 0x40U;
            }
            else if (rx_buff[0] == 'j')
            {
                if (0U == (g_test_mac->mac_base->NETWORK_CONFIG & GEM_JUMBO_FRAMES))
                {
                    PRINT_STRING("Jumbo packets enabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONFIG |= GEM_JUMBO_FRAMES;
                }
                else
                {
                    PRINT_STRING("Jumbo packets disabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_JUMBO_FRAMES);
                }
            }
            else if (rx_buff[0] == 'k')
            {
                g_reload = (g_reload != PACKET_IDLE) ? PACKET_IDLE : PACKET_ARMED;
                sprintf(info_string, "Capture reload is %s\n\r", g_reload ? "enabled" : "disabled");
                PRINT_STRING(info_string);
            }
            else if (rx_buff[0] == 'l')
            {
                g_loopback = !g_loopback;
                PRINT_STRING(g_loopback ? "SW Loopback on\n\r" : "SW Loopback off\n\r");
            }
            else if (rx_buff[0] == 'L')
            {
                g_link_status = !g_link_status;
                PRINT_STRING(g_link_status ? "Link status display on\n\r" : "Link status display off\n\r");
            }
            else if (((rx_buff[0] == 'm') || (rx_buff[0] == 'M')) &&
                     (MSS_MAC_DEV_PHY_VSC8221 != g_test_mac->phy_type))
            {
                int32_t tx_status;
                int rollover = 0;

                PRINT_STRING((rx_buff[0] == 'm') ? "Memory scan start - find fault\n\r" :
                                                   "Memory scan start - find no fault\n\r");
                g_test_mac->queue[0].tx_amba_errors = 0U;
                do
                {
                    if ((uintptr_t)tx_loc > (uintptr_t)(0x081E0000UL - 60UL))
                    {
                        PRINT_STRING("Transmit location reset to 0x08000000\n\r");
                        tx_loc = (volatile uint8_t *)0x08000000UL;
                        rollover++;
                    }
                    if (rollover > 1)
                    {
                        PRINT_STRING("At least 1 full scan performed - exiting test\n\r");
                        break;
                    }

                    tx_status = MSS_MAC_send_pkt(g_test_mac,
                                                 0U,
                                                 (const uint8_t *)(uintptr_t)tx_loc,
                                                 sizeof(tx_pak_arp) | g_crc,
                                                 (void *)0);

                    sprintf(info_string,
                            "TX status %d, location = %08lX\r",
                            (int)tx_status,
                            (unsigned long)(uintptr_t)tx_loc);
                    PRINT_STRING(info_string);

                    if (rx_buff[0] == 'm')
                    {
                        if (g_test_mac->queue[0].tx_amba_errors != 0U)
                        {
                            sprintf(info_string,
                                    "AMBA Error at location = %08lX\n\r",
                                    (unsigned long)(uintptr_t)tx_loc);
                            PRINT_STRING(info_string);
                            break;
                        }
                    }
                    else
                    {
                        if (g_test_mac->queue[0].tx_amba_errors == 0U)
                        {
                            sprintf(info_string,
                                    "No AMBA error at location = %08lX\n\r",
                                    (unsigned long)(uintptr_t)tx_loc);
                            PRINT_STRING(info_string);
                            break;
                        }
                        g_test_mac->queue[0].tx_amba_errors = 0U;
                    }

                    tx_loc += 16;
                } while (1);
            }
            else if (rx_buff[0] == 'n')
            {
                g_tx_add_1 = !g_tx_add_1;
                PRINT_STRING(g_tx_add_1 ? "TX loopback length increment enabled\n\r" :
                                          "TX loopback length increment disabled\n\r");
            }
            else if ((rx_buff[0] == 'o') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                volatile uint32_t *reg_ptr = (g_test_mac == &g_mac0) ?
                    &CFG_DDR_SGMII_PHY->CH0_CNTL.CH0_CNTL :
                    &CFG_DDR_SGMII_PHY->CH1_CNTL.CH1_CNTL;
                uint32_t temp_ctl = *reg_ptr;
                uint32_t odt = ((temp_ctl >> 8) + 1U) & 0x0000000FUL;

                sprintf(info_string, "TX odt changed to %d\n\r", (int)odt);
                PRINT_STRING(info_string);

                temp_ctl = (temp_ctl & 0xFFFFF0FFUL) | (odt << 8);
                *reg_ptr = temp_ctl;
            }
            else if ((rx_buff[0] == 'O') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                volatile uint32_t *reg_ptr = (g_test_mac == &g_mac0) ?
                    &CFG_DDR_SGMII_PHY->CH0_CNTL.CH0_CNTL :
                    &CFG_DDR_SGMII_PHY->CH1_CNTL.CH1_CNTL;
                uint32_t temp_ctl = *reg_ptr;
                uint32_t odt = ((temp_ctl >> 24) + 1U) & 0x0000000FUL;

                sprintf(info_string, "RX odt changed to %d\n\r", (int)odt);
                PRINT_STRING(info_string);

                temp_ctl = (temp_ctl & 0xF0FFFFFFUL) | (odt << 24);
                *reg_ptr = temp_ctl;
            }
            else if (rx_buff[0] == 'p')
            {
                if (0U == (g_test_mac->mac_base->NETWORK_CONFIG & GEM_COPY_ALL_FRAMES))
                {
                    g_test_mac->mac_base->NETWORK_CONFIG |= GEM_COPY_ALL_FRAMES;
                    PRINT_STRING("Promiscuous mode on\n\r");
                }
                else
                {
                    g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_COPY_ALL_FRAMES);
                    PRINT_STRING("Promiscuous mode off\n\r");
                }
            }
            else if (rx_buff[0] == 'P')
            {
                if (MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type)
                {
                    uint16_t phy_reg;
                    uint16_t loopback;

                    MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0001U);
                    phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 19U);
                    loopback = (phy_reg & 0x00E0U) >> 5;

                    if (0U == (loopback & 4U))      { loopback = 4U; }
                    else if (7U == loopback)        { loopback = 0U; }
                    else                            { loopback++; }

                    if (0U == loopback)      { PRINT_STRING("Disabling PHY SGMII loopback\n\r"); }
                    else if (4U == loopback) { PRINT_STRING("PHY PAD loopback enabled\n\r"); }
                    else if (5U == loopback) { PRINT_STRING("PHY Serial loopback enabled\n\r"); }
                    else if (6U == loopback) { PRINT_STRING("PHY Parallel loopback enabled\n\r"); }
                    else if (7U == loopback) { PRINT_STRING("PHY Recovered clock mode enabled\n\r"); }

                    phy_reg = (uint16_t)((phy_reg & 0xFF1FU) | (loopback << 5));
                    MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 19U, phy_reg);
                    MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0000U);
                }
                else if (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)
                {
                    uint16_t phy_reg;

                    if (0U == (vsc8221_loopback & 4U))  { vsc8221_loopback = 4U; }
                    else if (7U == vsc8221_loopback)    { vsc8221_loopback = 0U; }
                    else                                { vsc8221_loopback++; }

                    MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0000U);

                    if (0U == vsc8221_loopback)
                    {
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000, (uint16_t)(phy_reg & ~0x0800U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2, (uint16_t)(phy_reg & ~0x0001U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL, (uint16_t)(phy_reg & ~0x0020U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1, (uint16_t)(phy_reg & ~0x0008U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR, (uint16_t)(phy_reg & ~0x4000U));
                        PRINT_STRING("Disabling PHY SGMII loopback\n\r");
                    }
                    else if (4U == vsc8221_loopback)
                    {
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR, (uint16_t)(phy_reg & ~0x4000U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000, (uint16_t)(phy_reg & ~0x0800U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2, (uint16_t)(phy_reg & ~0x0001U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL, (uint16_t)(phy_reg & ~0x0020U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1, (uint16_t)(phy_reg | 0x0008U));
                        PRINT_STRING("PHY Far-End loopback enabled\n\r");
                    }
                    else if (5U == vsc8221_loopback)
                    {
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000, (uint16_t)(phy_reg & ~0x0800U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2, (uint16_t)(phy_reg & ~0x0001U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL, (uint16_t)(phy_reg & ~0x0020U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1, (uint16_t)(phy_reg & ~0x0008U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR, (uint16_t)(phy_reg | 0x4000U));
                        PRINT_STRING("PHY Near-End loopback enabled\n\r");
                    }
                    else if (6U == vsc8221_loopback)
                    {
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_1, (uint16_t)(phy_reg & ~0x0008U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BMCR, (uint16_t)(phy_reg & ~0x4000U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_CTRL1000, (uint16_t)(phy_reg | 0x1800U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_PHY_CTRL_2, (uint16_t)(phy_reg | 0x0001U));
                        phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL);
                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, MII_BYPASS_CTRL, (uint16_t)(phy_reg | 0x0020U));
                        PRINT_STRING("PHY Connector loopback enabled\n\r");
                    }
                    else if (7U == vsc8221_loopback)
                    {
                        PRINT_STRING("PHY Recovered clock transmission mode enabled\n\r");
                    }
                }
            }
            else if (rx_buff[0] == 'q')
            {
                volatile int32_t tx_status;
                int64_t q_loops = 0;

                PRINT_STRING("User mode loopback enabled. Press any key except s and r to exit.\n\r");
                PRINT_STRING("Press s to display stats and r to reset them.\n\r");
                g_loopback = 0;
                g_packet_select = 0;
                g_packet_state_0 = PKT_STATE_FREE;
                g_packet_state_1 = PKT_STATE_FREE;
                g_user_loopback = 1;

                g_test_mac->mac_base->INT_DISABLE = GEM_RECEIVE_OVERRUN_INT | GEM_RESP_NOT_OK_INT;

                for (;;)
                {
                    if (0 == (q_loops % 1000000))
                    {
                        rx_size = MSS_UART_get_rx(DEMO_UART, rx_buff, sizeof(rx_buff));
                        if (rx_size > 0U)
                        {
                            if (rx_buff[0] == 's')
                            {
                                uint32_t count;

                                sprintf(info_string,
                                        "\n\rRX %lu (%lu pkts), TX %lu (%lu pkts)\n\rRX Over Flow %lu, TX Retries %lu\n\r",
                                        (unsigned long)g_test_mac->queue[0].ingress,
                                        (unsigned long)rx_count,
                                        (unsigned long)g_test_mac->queue[0].egress,
                                        (unsigned long)tx_count,
                                        (unsigned long)g_test_mac->queue[0].rx_overflow,
                                        (unsigned long)g_tx_retry);
                                PRINT_STRING(info_string);
                                sprintf(info_string,
                                        "TX Pause %lu, RX Pause %lu, Pause Elapsed %lu\n\r",
                                        (unsigned long)g_test_mac->tx_pause,
                                        (unsigned long)g_test_mac->rx_pause,
                                        (unsigned long)g_test_mac->pause_elapsed);
                                PRINT_STRING(info_string);
                                sprintf(info_string,
                                        "HRESP not ok %lu RX Restarts %lu\n\r\n\r",
                                        (unsigned long)g_test_mac->queue[0].hresp_error,
                                        (unsigned long)g_test_mac->queue[0].rx_restart);
                                PRINT_STRING(info_string);
                                stats_dump();
                                sprintf(info_string,
                                        "User loopback dropped packets = %10d\n\r",
                                        g_rx_dropped);
                                PRINT_STRING(info_string);
                                sprintf(info_string,
                                        "transit 0 = %lu Transit 1 = %lu\n\r",
                                        (unsigned long)(g_done_0 - g_launch_0),
                                        (unsigned long)(g_done_1 - g_launch_1));
                                PRINT_STRING(info_string);
                                for (count = 0U; count != MSS_MAC_RX_RING_SIZE; count++)
                                {
                                    sprintf(info_string,
                                            "RX status[%u] = %08X, RX addr[%u] = %08X\n\r",
                                            (unsigned int)count,
                                            (unsigned int)g_test_mac->queue[0].rx_desc_tab[count].status,
                                            (unsigned int)count,
                                            (unsigned int)g_test_mac->queue[0].rx_desc_tab[count].addr_low);
                                    PRINT_STRING(info_string);
                                }
                                sprintf(info_string,
                                        "Next free RX descriptor = %u, First RX descriptor = %u\n\r",
                                        (unsigned int)g_test_mac->queue[0].next_free_rx_desc_index,
                                        (unsigned int)g_test_mac->queue[0].first_rx_desc_index);
                                PRINT_STRING(info_string);
                            }
                            else if (rx_buff[0] == 'r')
                            {
                                PRINT_STRING("GEM stats reset\n\r");
                                memset(stats, 0, sizeof(stats));
                                MSS_MAC_clear_statistics(g_test_mac);
                                rx_count = 0U;
                                tx_count = 0U;
                                g_rx_dropped = 0;
                            }
                            else
                            {
                                break;
                            }
                        }
                    }

                    q_loops++;

                    if (0 == g_packet_select)
                    {
                        if (PKT_STATE_RXED == g_packet_state_0)
                        {
                            g_packet_state_0 = PKT_STATE_SENT;
                            g_launch_0 = g_tick_counter;
                            tx_status = MSS_MAC_send_pkt(g_test_mac,
                                                         0U,
                                                         g_packet_data_0,
                                                         g_packet_length_0 | g_crc,
                                                         (void *)0);
                            if (MSS_MAC_SUCCESS != tx_status)
                            {
                                g_packet_state_0 = PKT_STATE_RXED;
                            }
                            else
                            {
                                g_tx_loop_count = 0;
                            }
                        }

                        if ((PKT_STATE_SENT == g_packet_state_0) && (g_tx_loop_count > 200000))
                        {
                            g_tx_loop_count = 0;
                            (void)MSS_MAC_send_pkt(g_test_mac,
                                                   0U,
                                                   g_packet_data_0,
                                                   g_packet_length_0 | g_crc,
                                                   (void *)0);
                        }
                    }
                    else
                    {
                        if (PKT_STATE_RXED == g_packet_state_1)
                        {
                            g_packet_state_1 = PKT_STATE_SENT;
                            g_launch_1 = g_tick_counter;
                            tx_status = MSS_MAC_send_pkt(g_test_mac,
                                                         0U,
                                                         g_packet_data_1,
                                                         g_packet_length_1 | g_crc,
                                                         (void *)0);
                            if (MSS_MAC_SUCCESS != tx_status)
                            {
                                g_packet_state_1 = PKT_STATE_RXED;
                            }
                        }

                        if ((PKT_STATE_SENT == g_packet_state_1) && (g_tx_loop_count > 200000))
                        {
                            g_tx_loop_count = 0;
                            (void)MSS_MAC_send_pkt(g_test_mac,
                                                   0U,
                                                   g_packet_data_1,
                                                   g_packet_length_1 | g_crc,
                                                   (void *)0);
                        }
                    }

                    if ((PKT_STATE_SENT == g_packet_state_1) ||
                        (PKT_STATE_SENT == g_packet_state_0))
                    {
                        g_tx_loop_count++;
                    }

                    if (0 == (q_loops % 16))
                    {
                        if (0U != (g_test_mac->mac_base->INT_MASK &
                                   (GEM_RECEIVE_COMPLETE | GEM_RX_USED_BIT_READ)))
                        {
                            g_test_mac->mac_base->INT_ENABLE =
                                GEM_RECEIVE_COMPLETE | GEM_RX_USED_BIT_READ;
                            g_test_mac->mac_base->INT_MASK = GEM_RECEIVE_COMPLETE;
                        }
                    }
                }

                g_test_mac->mac_base->INT_ENABLE = GEM_RECEIVE_OVERRUN_INT | GEM_RX_USED_BIT_READ |
                                                   GEM_RESP_NOT_OK_INT | GEM_RECEIVE_COMPLETE;
                g_user_loopback = 0;
                PRINT_STRING("User mode loopback disabled.\n\r");
            }
            else if (rx_buff[0] == 'r')
            {
                PRINT_STRING("Stats reset\n\r");
                memset(stats, 0, sizeof(stats));
                MSS_MAC_clear_statistics(g_test_mac);
                g_test_mac->queue[0].ingress = 0U;
                g_test_mac->queue[0].egress = 0U;
                g_test_mac->queue[0].hresp_error = 0U;
                g_test_mac->queue[0].rx_restart = 0U;
                g_test_mac->queue[0].rx_overflow = 0U;
                g_test_mac->tx_pause = 0U;
                g_test_mac->rx_pause = 0U;
                g_test_mac->pause_elapsed = 0U;

                g_tx_retry = 0U;
                tx_count = 0U;
                rx_count = 0U;
                copper_rx_good = 0U;
                phy_rx_err = 0U;
                phy_false_carrier = 0U;
                phy_link_disconnect = 0U;

#if defined(TARGET_G5_SOC) && defined(MSS_MAC_USE_PHY_VSC8575) && \
    (MSS_MAC_USE_PHY_VSC8575 || MSS_MAC_USE_PHY_VSC8575_LITE)
                mac_rx_good = 0U;
                mac_rx_err = 0U;
                mac_tx_good = 0U;
                mac_tx_err = 0U;
                if (MSS_MAC_DEV_PHY_VSC8575 == g_test_mac->phy_type)
                {
                    dump_vsc8575_regs(g_test_mac);
                }
#endif
            }
            else if (rx_buff[0] == 's')
            {
                sprintf(info_string,
                        "%s - Link is currently %s, Duplex = %s, ",
                        (&g_mac1 == g_test_mac) ? "GEM1" : "GEM0",
                        g_test_linkup ? "Up" : "Down",
                        g_test_fullduplex ? "Full" : "Half");
                PRINT_STRING(info_string);

                if (MSS_MAC_1000MBPS == g_test_speed)      { PRINT_STRING("Speed = 1Gb\n\r"); }
                else if (MSS_MAC_100MBPS == g_test_speed)  { PRINT_STRING("Speed = 100Mb\n\r"); }
                else if (MSS_MAC_10MBPS == g_test_speed)   { PRINT_STRING("Speed = 10Mb\n\r"); }
                else                                       { PRINT_STRING("Speed = Unknown\n\r"); }

                sprintf(info_string,
                        "RX %lu (%lu pkts), TX %lu (%lu pkts)\n\rRX Over Flow %lu, TX Retries %lu\n\r",
                        (unsigned long)g_test_mac->queue[0].ingress,
                        (unsigned long)rx_count,
                        (unsigned long)g_test_mac->queue[0].egress,
                        (unsigned long)tx_count,
                        (unsigned long)g_test_mac->queue[0].rx_overflow,
                        (unsigned long)g_tx_retry);
                PRINT_STRING(info_string);
                sprintf(info_string,
                        "TX Pause %lu, RX Pause %lu, Pause Elapsed %lu\n\r",
                        (unsigned long)g_test_mac->tx_pause,
                        (unsigned long)g_test_mac->rx_pause,
                        (unsigned long)g_test_mac->pause_elapsed);
                PRINT_STRING(info_string);
                sprintf(info_string,
                        "HRESP not ok %lu RX Restarts %lu\n\r\n\r",
                        (unsigned long)g_test_mac->queue[0].hresp_error,
                        (unsigned long)g_test_mac->queue[0].rx_restart);
                PRINT_STRING(info_string);
                stats_dump();
            }
            else if ((rx_buff[0] == 'S') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                PRINT_STRING("Starting MAC SGMII autonegotiation\n\r");
                msgmii_autonegotiate(g_test_mac);
                PRINT_STRING("MAC SGMII autonegotiation complete\n\r");
            }
            else if (rx_buff[0] == 't')
            {
                int32_t tx_status;
                add_on = 0U;
                memcpy(&tx_pak_arp[6], g_test_mac->mac_addr, 6U);
                tx_status = MSS_MAC_send_pkt(g_test_mac,
                                             0U,
                                             tx_pak_arp,
                                             sizeof(tx_pak_arp) | g_crc,
                                             (void *)0);
                sprintf(info_string, "TX status %d\n\r", (int)tx_status);
                PRINT_STRING(info_string);
            }
            else if (rx_buff[0] == 'T')
            {
                int32_t tx_status;
                volatile uint32_t *ctrl_reg = &g_test_mac->mac_base->NETWORK_CONFIG;

                memcpy(&tx_pak_arp[6], g_test_mac->mac_addr, 6U);
                tx_status = MSS_MAC_send_pkt(g_test_mac,
                                             0U,
                                             tx_packet_data,
                                             ((60U + add_on) | g_crc),
                                             (void *)0);
                sprintf(info_string,
                        "TX status %d, size %u\n\r",
                        (int)tx_status,
                        (unsigned int)(add_on + 60U));
                PRINT_STRING(info_string);

                if (0U != (*ctrl_reg & GEM_JUMBO_FRAMES))
                {
                    add_on += 100U;
                    if (add_on > 10440U) { add_on = 0U; }
                }
                else
                {
                    add_on++;
                    if (add_on > 68U) { add_on = 0U; }
                }
            }
            else if ((rx_buff[0] == 'u') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                uint32_t temp_net_config = g_test_mac->mac_base->NETWORK_CONFIG ^ GEM_PCS_SELECT;
                g_test_mac->mac_base->NETWORK_CONFIG = temp_net_config;
                PRINT_STRING((temp_net_config & GEM_PCS_SELECT) ? "PCS is enabled\r\n" : "PCS is disabled\r\n");
            }
            else if ((rx_buff[0] == 'U') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                uint32_t temp_net_config = g_test_mac->mac_base->NETWORK_CONFIG ^ GEM_SGMII_MODE_ENABLE;
                g_test_mac->mac_base->NETWORK_CONFIG = temp_net_config;
                PRINT_STRING((temp_net_config & GEM_SGMII_MODE_ENABLE) ? "SGMII mode is enabled\r\n" : "SGMII mode is disabled\r\n");
            }
            else if ((rx_buff[0] == 'v') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                uint32_t temp_pcs_control = g_test_mac->mac_base->PCS_CONTROL ^ GEM_LOOPBACK_MODE;
                g_test_mac->mac_base->PCS_CONTROL = temp_pcs_control;
                PRINT_STRING((temp_pcs_control & GEM_LOOPBACK_MODE) ? "PCS Loopback mode is enabled\r\n" : "PCS Loopback mode is disabled\r\n");
            }
            else if ((rx_buff[0] == 'V') &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                uint32_t temp_pcs_control = g_test_mac->mac_base->PCS_CONTROL ^ GEM_ENABLE_AUTO_NEG;
                uint16_t phy_reg;

                g_test_mac->mac_base->PCS_CONTROL = temp_pcs_control;
                phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 27U);
                if (temp_pcs_control & GEM_ENABLE_AUTO_NEG)
                {
                    PRINT_STRING("PCS autonegotiation is enabled\r\n");
                    phy_reg &= 0x0FFFU;
                }
                else
                {
                    PRINT_STRING("PCS autonegotiation is disabled\r\n");
                    phy_reg |= 0xE000U;
                }
                MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 27U, phy_reg);
            }
            else if ((rx_buff[0] == 'w') || (rx_buff[0] == 'W'))
            {
                int32_t tx_status;
                uint8_t temp_pkt[128];
                int loops = 0;
                mss_mac_stat_t count;
                int inner = 0;
                int inner2 = 0;

                tx_loc = (volatile uint8_t *)0x08000000UL;
                g_test_mac->queue[0].nb_available_tx_desc = (uint32_t)MSS_MAC_TX_RING_SIZE;
                PRINT_STRING((rx_buff[0] == 'w') ? "Memory packet dump start - bad len\n\r" :
                                                   "Memory packet dump start - good len\n\r");
                do
                {
                    if ((uintptr_t)tx_loc > (uintptr_t)(0x081E0000UL - 60UL))
                    {
                        inner++;
                        if (4 == inner)
                        {
                            PRINT_STRING("Full scan performed - exiting test\n\r");
                            break;
                        }
                        tx_loc = (volatile uint8_t *)0x08000000UL;
                    }

                    memcpy(temp_pkt, (const void *)(uintptr_t)tx_loc, sizeof(temp_pkt));
                    if (rx_buff[0] == 'W')
                    {
                        temp_pkt[12] = 0x08;
                        temp_pkt[13] = 0x06;
                    }

                    inner2 = 0;
                    do
                    {
                        tx_status = MSS_MAC_send_pkt(g_test_mac,
                                                     0U,
                                                     temp_pkt,
                                                     sizeof(tx_pak_arp) | g_crc,
                                                     (void *)0);
                        inner2++;
                        if (inner2 > 2000)
                        {
                            tx_status = 2;
                        }
                    } while (tx_status == 0);

                    if (tx_status != MSS_MAC_SUCCESS)
                    {
                        PRINT_STRING("Persistent transmission error - exiting test\n\r");
                        break;
                    }

                    if (0 == (loops % 64))
                    {
                        sprintf(info_string,
                                "TX status %d, location = %08lX\r",
                                (int)tx_status,
                                (unsigned long)(uintptr_t)tx_loc);
                        PRINT_STRING(info_string);
                        for (count = MSS_MAC_TX_OCTETS_LOW; count != MSS_MAC_LAST_STAT; count++)
                        {
                            stats[count] += MSS_MAC_read_stat(g_test_mac, count);
                        }
                    }

                    tx_loc += 16;
                    loops++;
                } while (1);
            }
            else if (rx_buff[0] == 'x')
            {
                g_phy_dump = !g_phy_dump;
                PRINT_STRING(g_phy_dump ? "Phy register dump enabled\n\r" : "Phy register dump disabled\n\r");
            }
            else if (rx_buff[0] == 'X')
            {
                /* Single-packet driver (v1.5.101): transmit 10 ARP packets sequentially */
                int32_t tx_status = MSS_MAC_SUCCESS;
                int count;
                int retry;

                memcpy(&tx_pak_arp[6], g_test_mac->mac_addr, 6U);
                for (count = 0; count < 10; count++)
                {
                    retry = 0;
                    do
                    {
                        tx_status = MSS_MAC_send_pkt(g_test_mac,
                                                     0U,
                                                     tx_pak_arp,
                                                     sizeof(tx_pak_arp) | g_crc,
                                                     (void *)0);
                        retry++;
                    } while ((tx_status != MSS_MAC_SUCCESS) && (retry < 100000));

                    if (tx_status != MSS_MAC_SUCCESS)
                    {
                        break;
                    }
                }
                sprintf(info_string, "TX burst sent %d/10 (last status %d)\n\r", count, (int)tx_status);
                PRINT_STRING(info_string);
            }
            else if ((rx_buff[0] == 'Y') || (rx_buff[0] == 'y'))
            {
                /* Single-packet driver (v1.5.101): timed transmit stress test */
                int32_t tx_status;
                uint8_t temp_pkt[1518];
                int inner = 0;
                int inner2 = 0;
                volatile uint32_t dummy = 0U;
                uint64_t start_time = g_tick_counter;
                uint32_t packet_size = (rx_buff[0] == 'Y') ? 64U : 1518U;
                uint64_t timeout_value = (rx_buff[0] == 'Y') ? 545000U : 600000U;

                tx_loc = (volatile uint8_t *)0x08000000UL;
                g_test_mac->queue[0].nb_available_tx_desc = (uint32_t)MSS_MAC_TX_RING_SIZE;
                PRINT_STRING((rx_buff[0] == 'Y') ?
                             "10 Minute 64 byte packet dump start\n\r" :
                             "10 Minute 1518 byte packet dump start\n\r");

                do
                {
                    if ((uintptr_t)tx_loc > (uintptr_t)(0x081E0000UL - 60UL))
                    {
                        inner++;
                        if (100 == inner)
                        {
                            PRINT_STRING("Too many passes executed - exiting test\n\r");
                            break;
                        }
                        tx_loc = (volatile uint8_t *)0x08000000UL;
                    }

                    while (0U != (g_test_mac->mac_base->TRANSMIT_STATUS & GEM_TRANSMIT_GO))
                    {
                        dummy++;
                    }
                    (void)dummy;

                    memcpy(temp_pkt, (const void *)(uintptr_t)tx_loc, packet_size);
                    temp_pkt[12] = 0x08;
                    temp_pkt[13] = 0x06;

                    inner2 = 0;
                    do
                    {
                        tx_status = MSS_MAC_send_pkt(g_test_mac,
                                                     0U,
                                                     temp_pkt,
                                                     packet_size | g_crc,
                                                     (void *)0);
                        inner2++;
                        if (inner2 > 2000)
                        {
                            tx_status = 2;
                        }
                    } while (tx_status == 0);

                    if (tx_status != MSS_MAC_SUCCESS)
                    {
                        PRINT_STRING("Persistent transmission error - exiting test\n\r");
                        break;
                    }

                    if ((g_tick_counter - start_time) > timeout_value)
                    {
                        PRINT_STRING("Time's up - exiting test\n\r");
                        break;
                    }

                    tx_loc += 16;
                } while (1);
            }
            else if (rx_buff[0] == 'z')
            {
                g_crc = g_crc ? 0U : 0x80000000UL;
                if (g_crc)
                {
                    PRINT_STRING("CRC passthrough enabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_FCS_REMOVE);
                    g_test_mac->mac_base->NETWORK_CONFIG |= GEM_IGNORE_RX_FCS;
                }
                else
                {
                    PRINT_STRING("CRC passthrough disabled\n\r");
                    g_test_mac->mac_base->NETWORK_CONFIG |= GEM_FCS_REMOVE;
                    g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_IGNORE_RX_FCS);
                }
            }
            else if (rx_buff[0] == '.')
            {
                MSS_MAC_tx_enable(g_test_mac);
                g_test_mac->mac_base->TX_PAUSE_QUANTUM = 0x00020001UL;
                g_test_mac->mac_base->TX_PAUSE_QUANTUM1 = 0x00040003UL;
                g_test_mac->mac_base->TX_PAUSE_QUANTUM2 = 0x00060005UL;
                g_test_mac->mac_base->TX_PAUSE_QUANTUM3 = 0x00080007UL;
                g_test_mac->mac_base->TX_PFC_PAUSE = 0x000000FFUL;
                g_test_mac->mac_base->NETWORK_CONFIG |= GEM_PAUSE_ENABLE;
                g_test_mac->mac_base->NETWORK_CONTROL |=
                    GEM_TRANSMIT_PFC_PRIORITY_BASED_PAUSE_FRAME | GEM_PFC_CTRL;
                PRINT_STRING("Transmit Priority Based Pause Frame\n\r");
            }
            else if (rx_buff[0] == ',')
            {
                MSS_MAC_tx_enable(g_test_mac);
                g_test_mac->mac_base->NETWORK_CONTROL &= (uint32_t)(~GEM_PFC_CTRL);
                g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_PAUSE_ENABLE);
                g_test_mac->mac_base->NETWORK_CONTROL |= GEM_TX_PAUSE_FRAME_ZERO;
                PRINT_STRING("Transmit Zero Quantum Pause Frame\n\r");
            }
            else if (rx_buff[0] == '\'')
            {
                MSS_MAC_tx_enable(g_test_mac);
                g_test_mac->mac_base->NETWORK_CONTROL &= (uint32_t)(~GEM_PFC_CTRL);
                g_test_mac->mac_base->NETWORK_CONFIG &= (uint32_t)(~GEM_PAUSE_ENABLE);
                g_test_mac->mac_base->NETWORK_CONTROL |= GEM_TX_PAUSE_FRAME_REQ;
                PRINT_STRING("Transmit Pause Frame\n\r");
            }
            else if (rx_buff[0] == '+')
            {
                g_tx_adjust++;
                PRINT_STRING("TX loopback length adjust incremented\n\r");
            }
            else if (rx_buff[0] == '-')
            {
                if (1 != g_tx_adjust)
                {
                    g_tx_adjust--;
                    PRINT_STRING("TX loopback length adjust decremented\n\r");
                }
            }
            else if (((rx_buff[0] == '#') || (rx_buff[0] == '~')) &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                volatile uint32_t *reg_ptr = (g_test_mac == &g_mac0) ?
                    &CFG_DDR_SGMII_PHY->CH0_CNTL.CH0_CNTL :
                    &CFG_DDR_SGMII_PHY->CH1_CNTL.CH1_CNTL;
                uint32_t temp_ctl = *reg_ptr;
                uint32_t drive = (temp_ctl >> 4) & 0x0000000FUL;

                drive = ((rx_buff[0] == '#') ? (drive + 1U) : (drive - 1U)) & 0x0000000FUL;
                sprintf(info_string, "TX Drive Strength changed to %d\n\r", (int)drive);
                PRINT_STRING(info_string);

                *reg_ptr = (temp_ctl & 0xFFFFFF0FUL) | (drive << 4);
            }
            else if (((rx_buff[0] == '>') || (rx_buff[0] == '<')) &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                uint16_t phy_reg;
                uint16_t drive;

                MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0001U);
                phy_reg = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 17U);
                drive = (phy_reg & 0x001CU) >> 2;
                if (rx_buff[0] == '>')
                {
                    if (drive < 5U) { drive++; }
                }
                else
                {
                    if (drive > 0U) { drive--; }
                }

                phy_reg = (uint16_t)((phy_reg & 0xFFE3U) | (drive << 2));
                sprintf(info_string, "PHY MAC Drive Strength changed to %d\n\r", (int)drive);
                PRINT_STRING(info_string);

                MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 17U, phy_reg);
                MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, 0x0000U);
            }
            else if (((rx_buff[0] == '[') || (rx_buff[0] == ']')) &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                volatile uint32_t *reg_ptr = (g_test_mac == &g_mac0) ?
                    &CFG_DDR_SGMII_PHY->CH0_CNTL.CH0_CNTL :
                    &CFG_DDR_SGMII_PHY->CH1_CNTL.CH1_CNTL;
                uint32_t temp_ctl = *reg_ptr;
                uint32_t offset = (temp_ctl >> 2) & 0x00000003UL;

                offset = ((rx_buff[0] == ']') ? (offset + 1U) : (offset - 1U)) & 0x00000003UL;
                sprintf(info_string, "TX common mode offset changed to %d\n\r", (int)offset);
                PRINT_STRING(info_string);

                *reg_ptr = (temp_ctl & 0xFFFFFFF3UL) | (offset << 2);
            }
            else if (((rx_buff[0] == '(') || (rx_buff[0] == ')')) &&
                     ((MSS_MAC_DEV_PHY_VSC8662 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8541 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8575 == g_test_mac->phy_type) ||
                      (MSS_MAC_DEV_PHY_VSC8221 == g_test_mac->phy_type)))
            {
                uint8_t input_char = 0U;
                uint8_t number_buf[5];
                int str_index = 0;
                uint32_t number = 0U;
                uint16_t reg_val;
                uint8_t reg_number;
                uint16_t page_number;
                uint16_t old_page;

                PRINT_STRING("Enter PHY register number (decimal): ");

                for (;;)
                {
                    rx_size = MSS_UART_get_rx(DEMO_UART, &input_char, 1U);
                    if (rx_size > 0U)
                    {
                        if (27U == input_char)
                        {
                            PRINT_STRING("\n\rCancelled\n\r");
                            break;
                        }
                        else if (isdigit(input_char))
                        {
                            MSS_UART_polled_tx(DEMO_UART, &input_char, 1U);
                            number_buf[str_index++] = input_char;
                        }
                        else if (13U == input_char)
                        {
                            number_buf[str_index] = 0U;
                            str_index = 4;
                        }
                    }

                    number_buf[str_index] = 0U;
                    if (27U == input_char) { break; }
                    if (str_index == 4)
                    {
                        number = (uint32_t)strtoul((char *)number_buf, 0, 10);
                        break;
                    }
                }

                if (27U != input_char)
                {
                    reg_number = (uint8_t)((number % 100U) % 32U);
                    page_number = (uint16_t)(number / 100U);
                    if ((page_number != 0U) && (page_number != 1U) && (page_number != 16U))
                    {
                        page_number = 0U;
                    }

                    old_page = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U);
                    MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, page_number);

                    reg_val = MSS_MAC_read_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, reg_number);
                    sprintf(info_string, "\r\nPage %u, Register %u = %04X\n\r",
                            (unsigned int)page_number,
                            (unsigned int)reg_number,
                            (unsigned int)reg_val);
                    PRINT_STRING(info_string);

                    if (rx_buff[0] == ')')
                    {
                        str_index = 0;
                        number = 0U;
                        input_char = 0U;
                        PRINT_STRING("Enter new reg value (hex): ");

                        for (;;)
                        {
                            rx_size = MSS_UART_get_rx(DEMO_UART, &input_char, 1U);
                            if (rx_size > 0U)
                            {
                                if (27U == input_char)
                                {
                                    PRINT_STRING("\n\rCancelled\n\r");
                                    break;
                                }
                                else if (isxdigit(input_char))
                                {
                                    MSS_UART_polled_tx(DEMO_UART, &input_char, 1U);
                                    number_buf[str_index++] = input_char;
                                }
                                else if (13U == input_char)
                                {
                                    number_buf[str_index] = 0U;
                                    str_index = 4;
                                }
                            }

                            number_buf[str_index] = 0U;
                            if (27U == input_char) { break; }
                            if (str_index == 4)
                            {
                                number = (uint32_t)strtoul((char *)number_buf, 0, 16);
                                break;
                            }
                        }

                        if (27U != input_char)
                        {
                            MSS_MAC_write_phy_reg(g_test_mac,
                                                  (uint8_t)g_test_mac->phy_addr,
                                                  reg_number,
                                                  (uint16_t)number);
                            reg_val = MSS_MAC_read_phy_reg(g_test_mac,
                                                           (uint8_t)g_test_mac->phy_addr,
                                                           reg_number);
                            sprintf(info_string, "\r\nPage %u, Register %u = %04X\n\r",
                                    (unsigned int)page_number,
                                    (unsigned int)reg_number,
                                    (unsigned int)reg_val);
                            PRINT_STRING(info_string);
                        }

                        MSS_MAC_write_phy_reg(g_test_mac, (uint8_t)g_test_mac->phy_addr, 31U, old_page);
                    }
                }
            }
            else if ((rx_buff[0] >= '2') && (rx_buff[0] <= '8'))
            {
                mss_mac_speed_mode_t speed = (mss_mac_speed_mode_t)(rx_buff[0] - '2');
                uint32_t sel = MSS_MAC_ANEG_ALL_SPEEDS;

                switch (speed)
                {
                    case MSS_MAC_10_HDX:   sel = MSS_MAC_ANEG_10M_HD;    break;
                    case MSS_MAC_10_FDX:   sel = MSS_MAC_ANEG_10M_FD;    break;
                    case MSS_MAC_100_HDX:  sel = MSS_MAC_ANEG_100M_HD;   break;
                    case MSS_MAC_100_FDX:  sel = MSS_MAC_ANEG_100M_FD;   break;
                    case MSS_MAC_1000_HDX: sel = MSS_MAC_ANEG_1000M_HD;  break;
                    case MSS_MAC_1000_FDX: sel = MSS_MAC_ANEG_1000M_FD;  break;
                    default:               sel = MSS_MAC_ANEG_ALL_SPEEDS; break;
                }

                g_test_mac->speed_mode = speed;
                g_test_mac->speed_duplex_select = sel;

                PRINT_STRING("Selecting speed mode of ");
                PRINT_STRING(speed_strings[speed]);
                PRINT_STRING("\n\r");

                g_test_mac->phy_set_link_speed(g_test_mac, sel);
                g_test_mac->phy_autonegotiate(g_test_mac);
            }
            else
            {
                MSS_UART_polled_tx(DEMO_UART, rx_buff, (uint32_t)rx_size);
            }
        }
    }
}