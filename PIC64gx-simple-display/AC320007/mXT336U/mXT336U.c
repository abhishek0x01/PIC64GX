#include "mXT336U.h"
#include <string.h>

/* 1. Include the PolarFire SoC HAL to define PLIC_IRQn_Type */
#include "pic64gx_hal/mss_hal.h"
/* PolarFire SoC / Platform I2C Driver Headers */
#include "drivers/mss/mss_i2c/mss_i2c.h"
#include "drivers/mss/mss_gpio/mss_gpio.h"

/* 
 * Select MSS I2C Peripheral Handle. 
 * Depending on your AXI switch setup, this could be:
 * g_mss_i2c0_lo, g_mss_i2c1_lo, g_mss_i2c0_hi, or g_mss_i2c1_hi
 */
#define MXT_I2C_INSTANCE         g_mss_i2c0_lo

/* Pin configuration for ~CHG (Interrupt) */
#define TFT_TOUCH_CHG_PORT       GPIO2_LO
#define TFT_TOUCH_CHG_PIN        MSS_GPIO_21

/* Data Structures for Object-Based Protocol (OBP) */
struct mxt_info {
    uint8_t family_id;
    uint8_t variant_id;
    uint8_t version;
    uint8_t build;
    uint8_t matrix_xsize;
    uint8_t matrix_ysize;
    uint8_t object_num;
} __attribute__((packed));

struct mxt_object {
    uint8_t type;
    uint16_t start_address;
    uint8_t size_minus_one;
    uint8_t instances_minus_one;
    uint8_t num_report_ids;
} __attribute__((packed));

/* Private Cached Driver State */
static uint16_t t5_address = 0;
static uint8_t  t5_msg_size = 0;
static uint8_t  t100_reportid_min = 0;
static uint8_t  t100_reportid_max = 0;

static uint16_t current_x = 0;
static uint16_t current_y = 0;
static bool     touch_detected = false;

/* 
 * Hardware Helper: I2C Read Block using MSS I2C Master API 
 */
static bool i2c_read_reg(uint16_t reg_addr, uint8_t *p_buf, uint16_t len)
{
    /* maXTouch uses Little-Endian 16-bit register addresses */
    uint8_t addr_buf[2] = { reg_addr & 0xFF, (reg_addr >> 8) & 0xFF };
    mss_i2c_status_t status;
    
    /* Initiate the write-read transaction[cite: 9] */
    MSS_I2C_write_read(&MXT_I2C_INSTANCE,MXT336U_I2C_ADDR,addr_buf,2,p_buf,len,MSS_I2C_RELEASE_BUS);
    
    /* 
     * Block until the I2C transaction finishes.
     * Using MSS_I2C_NO_TIMEOUT ensures it will not arbitrarily timeout 
     * if SysTick is not configured[cite: 9]. 
     */
    status = MSS_I2C_wait_complete(&MXT_I2C_INSTANCE, MSS_I2C_NO_TIMEOUT);
    
    return (status == MSS_I2C_SUCCESS);
}

/* Initialize the mXT336U Controller */
void mXT336U_Init(void)
{
    struct mxt_info dev_info;
    uint8_t report_id = 1;

    /* Note: Ensure MSS_I2C_init() is called somewhere in your main setup 
       before calling this function[cite: 9]. */

    // 1. Read Information Block starting at 0x0000
    if (!i2c_read_reg(0x0000, (uint8_t*)&dev_info, sizeof(struct mxt_info))) {
        return; // Initialization failed: check I2C wiring/pullups
    }

    // 2. Read Object Table
    uint16_t object_table_size = dev_info.object_num * sizeof(struct mxt_object);
    struct mxt_object object_table[dev_info.object_num];

    if (!i2c_read_reg(sizeof(struct mxt_info), (uint8_t*)object_table, object_table_size)) {
        return;
    }

    // 3. Locate T5 (Message Processor) & T100 (Multitouch Engine)
    for (int i = 0; i < dev_info.object_num; i++) {
        struct mxt_object *obj = &object_table[i];
        
        uint8_t min_id = 0, max_id = 0;
        if (obj->num_report_ids) {
            min_id = report_id;
            report_id += obj->num_report_ids * (obj->instances_minus_one + 1);
            max_id = report_id - 1;
        }

        if (obj->type == MXT_GEN_MESSAGE_T5) {
            t5_address = obj->start_address;
            t5_msg_size = obj->size_minus_one + 1;
        } 
        else if (obj->type == MXT_TOUCH_MULTITOUCH_T100) {
            t100_reportid_min = min_id;
            t100_reportid_max = max_id;
        }
    }
}

/* Process pending messages from the T5 Message Queue */
bool mXT336U_Update(void)
{
    // Check if ~CHG line is active (LOW indicates data ready)
    uint32_t chg_state = MSS_GPIO_get_inputs(TFT_TOUCH_CHG_PORT) & (1 << TFT_TOUCH_CHG_PIN);
    if (chg_state != 0) {
        return touch_detected; // No new I2C messages available
    }

    uint8_t msg[10] = {0};

    if (!i2c_read_reg(t5_address, msg, t5_msg_size)) {
        return false;
    }

    uint8_t report_id = msg[0];

    // Check if message belongs to T100 Touch object
    if (report_id >= t100_reportid_min && report_id <= t100_reportid_max) {
        uint8_t status = msg[1];
        uint16_t raw_x = msg[2] | (msg[3] << 8);
        uint16_t raw_y = msg[4] | (msg[5] << 8);
        uint8_t event = status & 0x0F;

        // Process Touch Events: 0x4 = Down, 0x1 = Move, 0x5 = Up
        if (event == 0x4 || event == 0x1) {
            touch_detected = true;
            
            #if MXT336U_SWAP_XY
                uint16_t temp = raw_x; raw_x = raw_y; raw_y = temp;
            #endif

            #if MXT336U_MIRROR_X
                raw_x = MXT336U_MAX_X - raw_x;
            #endif

            #if MXT336U_MIRROR_Y
                raw_y = MXT336U_MAX_Y - raw_y;
            #endif

            current_x = raw_x;
            current_y = raw_y;
        } 
        else if (event == 0x5) {
            touch_detected = false;
        }
    }

    return touch_detected;
}

/* Get X Coordinate */
uint16_t getX(void)
{
    mXT336U_Update();
    return touch_detected ? current_x : 0;
}

/* Get Y Coordinate */
uint16_t getY(void)
{
    mXT336U_Update();
    return touch_detected ? current_y : 0;
}

/* Get Touch Detection State */
bool isTouched(void)
{
    return mXT336U_Update();
}
