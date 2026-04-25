#ifndef NODE_ID_H
#define NODE_ID_H

#include "stm32f10x.h"

/* Flash存储地址：使用最后一个Page（STM32F103C8T6共64KB，Page63）*/
#define NODE_ID_FLASH_PAGE_ADDR   0x0800FC00UL
#define NODE_ID_MAGIC             0xABCDEF00UL  /* 魔数，用于验证有效性 */

typedef struct {
    uint32_t magic;      
    uint32_t node_id;    /* 持久化节点ID */
    uint32_t checksum;   /* magic ^ node_id 校验 */
} NodeIDStorage_t;

uint32_t node_id_get(void);
void node_id_init(void);

#endif