#ifndef MXT336U_H_
#define MXT336U_H_

#include <stdint.h>
#include <stdbool.h>

/* I2C Slave Address for maXTouch (Default: 0x4A or 0x4B) */
#define MXT336U_I2C_ADDR         0x4A

/* Display resolution configuration */
#define MXT336U_MAX_X            479
#define MXT336U_MAX_Y            319

/* Axis Mirroring & Swapping Options */
#define MXT336U_MIRROR_X         0
#define MXT336U_MIRROR_Y         0
#define MXT336U_SWAP_XY          0

/* Object Types */
#define MXT_GEN_MESSAGE_T5       5
#define MXT_TOUCH_MULTITOUCH_T100 100

/* Public API Functions (Matching XPT2046 interface pattern) */
void mXT336U_Init(void);
bool mXT336U_Update(void);
uint16_t getX(void);
uint16_t getY(void);
bool isTouched(void);

#endif /* MXT336U_H_ */