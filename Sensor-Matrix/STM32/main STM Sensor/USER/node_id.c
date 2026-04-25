/*
  STM32F103C8T6 Sensor Unit for Vibrant Motion Program
  Node ID Generation Module - Multi-Entropy Persistent ID
  
  Version 2.0.0, 260407
  node_id.c

  Copyright (c) 2025 Vibrant Motion, the Project. All rights reserved.
  
  熵源组合策略：
  [1] STM32 UID寄存器（兼容有效/全零两种情况）
  [2] Flash Option Bytes（出厂写保护配置，每片唯一概率高）
  [3] ADC多通道过采样热噪声（随机性强）
  [4] TIM3精密上电时序（晶振起振抖动）
  [5] 内部温度传感器（环境+工艺差异）
*/

#include "node_id.h"
#include "delay.h"  /* 使用 Initial_Timer3 / get_local_micros */
#include <string.h>
#include "stm32f10x_adc.h"
#include "stm32f10x_flash.h"

/* ================================================================
   内部静态变量
   ================================================================ */
static uint32_t s_node_id = 0;
static uint8_t  s_initialized = 0;

/* ================================================================
   熵源1：UID寄存器读取（带全零检测）
   ================================================================ */
static uint32_t entropy_uid(void)
{
    uint32_t *uid = (uint32_t *)0x1FFFF7E8UL;
    uint32_t u0 = uid[0], u1 = uid[1], u2 = uid[2];
    
    /* 检测全零批次 */
    if ((u0 | u1 | u2) == 0) {
        return 0;  /* 返回0，后续融合时作为无效源处理 */
    }
    
    /* FNV-1a 哈希，比简单XOR分布更均匀 */
    uint32_t hash = 2166136261UL;
    hash ^= u0; hash *= 16777619UL;
    hash ^= u1; hash *= 16777619UL;
    hash ^= u2; hash *= 16777619UL;
    return hash;
}

/* ================================================================
   熵源2：Flash Option Bytes
   地址0x1FFFF800，包含读保护/写保护配置，出厂差异较大
   ================================================================ */
static uint32_t entropy_option_bytes(void)
{
    /* Option Bytes 布局（STM32F1）：
       0x1FFFF800: RDP + USER
       0x1FFFF804: Data0 + Data1  ← 可用户写入，用于存储产线序号
       0x1FFFF808: WRP0 + WRP1
       0x1FFFF80C: WRP2 + WRP3   */
    uint32_t *ob = (uint32_t *)0x1FFFF800UL;
    
    uint32_t hash = 2166136261UL;
    for (int i = 0; i < 4; i++) {
        hash ^= ob[i];
        hash *= 16777619UL;
    }
    return hash;
}

/* ================================================================
   熵源3：ADC热噪声过采样
   采集：内部参考电压通道(Vrefint) + 温度传感器 + VDDA
   多次采样取XOR+求和，获取量化噪声熵
   ================================================================ */
static void adc_entropy_init(void)
{
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
    
    ADC_InitTypeDef ADC_InitStructure;
    ADC_InitStructure.ADC_Mode               = ADC_Mode_Independent;
    ADC_InitStructure.ADC_ScanConvMode       = DISABLE;
    ADC_InitStructure.ADC_ContinuousConvMode = DISABLE;
    ADC_InitStructure.ADC_ExternalTrigConv   = ADC_ExternalTrigConv_None;
    ADC_InitStructure.ADC_DataAlign          = ADC_DataAlign_Right;
    ADC_InitStructure.ADC_NbrOfChannel       = 1;
    ADC_Init(ADC1, &ADC_InitStructure);
    
    /* 使能内部温度传感器和Vrefint */
    ADC_TempSensorVrefintCmd(ENABLE);
    ADC_Cmd(ADC1, ENABLE);
    
    /* 复位校准 */
    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1));
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1));
}

static uint16_t adc_read_channel(uint8_t channel)
{
    ADC_RegularChannelConfig(ADC1, channel, 1, ADC_SampleTime_239Cycles5);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    while (!ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC));
    return ADC_GetConversionValue(ADC1);
}

static uint32_t entropy_adc_noise(void)
{
    adc_entropy_init();
    
    uint32_t hash = 2166136261UL;
    uint32_t accumulator = 0;
    
    /* 对温度传感器(CH17)和Vrefint(CH16)各采样32次 */
    for (int i = 0; i < 32; i++) {
        uint16_t temp_raw  = adc_read_channel(ADC_Channel_TempSensor); /* CH17 */
        uint16_t vref_raw  = adc_read_channel(ADC_Channel_Vrefint);    /* CH16 */
        
        /* 使用最低2位（噪声位），累积随机性 */
        accumulator = (accumulator << 1) ^ (temp_raw & 0x03);
        accumulator = (accumulator << 1) ^ (vref_raw & 0x03);
        
        /* FNV混合全值 */
        hash ^= ((uint32_t)temp_raw << 16) | vref_raw;
        hash *= 16777619UL;
        
        /* 短暂延迟让热噪声变化 */
        for (volatile int d = 0; d < 50; d++);
    }
    
    hash ^= accumulator;
    hash *= 16777619UL;
    
    /* 关闭ADC节省功耗 */
    ADC_TempSensorVrefintCmd(DISABLE);
    ADC_Cmd(ADC1, DISABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, DISABLE);
    
    return hash;
}

/* ================================================================
   熵源4：上电TIM3时序抖动
   晶振起振时间受环境温度、批次工艺影响，具有微秒级差异
   需在 Initial_Timer3() 之后调用
   ================================================================ */
static uint32_t entropy_startup_timing(void)
{
    /* 读取当前本地微秒计数（上电到此处的时间，晶振抖动体现于此） */
    uint32_t t0 = get_local_micros();
    
    /* 使用SysTick精度补充 */
    uint32_t systick_val = SysTick->VAL;
    
    uint32_t hash = 2166136261UL;
    hash ^= t0;          hash *= 16777619UL;
    hash ^= systick_val; hash *= 16777619UL;
    hash ^= (t0 ^ (systick_val << 16));
    hash *= 16777619UL;
    
    return hash;
}

/* ================================================================
   Flash 读写接口
   ================================================================ */
static uint8_t flash_read_node_id(uint32_t *out_id)
{
    NodeIDStorage_t *p = (NodeIDStorage_t *)NODE_ID_FLASH_PAGE_ADDR;
    
    if (p->magic    != NODE_ID_MAGIC) return 0;
    if (p->checksum != (p->magic ^ p->node_id)) return 0;
    if (p->node_id  == 0 || p->node_id == 0xFFFFFFFFUL) return 0;
    
    *out_id = p->node_id;
    return 1;
}

static uint8_t flash_write_node_id(uint32_t node_id)
{
    FLASH_Unlock();
    
    /* 擦除目标Page */
    FLASH_Status status = FLASH_ErasePage(NODE_ID_FLASH_PAGE_ADDR);
    if (status != FLASH_COMPLETE) {
        FLASH_Lock();
        return 0;
    }
    
    /* 写入 magic */
    status = FLASH_ProgramWord(NODE_ID_FLASH_PAGE_ADDR + 0, NODE_ID_MAGIC);
    if (status != FLASH_COMPLETE) { FLASH_Lock(); return 0; }
    
    /* 写入 node_id */
    status = FLASH_ProgramWord(NODE_ID_FLASH_PAGE_ADDR + 4, node_id);
    if (status != FLASH_COMPLETE) { FLASH_Lock(); return 0; }
    
    /* 写入 checksum */
    status = FLASH_ProgramWord(NODE_ID_FLASH_PAGE_ADDR + 8, NODE_ID_MAGIC ^ node_id);
    if (status != FLASH_COMPLETE) { FLASH_Lock(); return 0; }
    
    FLASH_Lock();
    
    /* 回读校验 */
    uint32_t verify_id;
    return flash_read_node_id(&verify_id) && (verify_id == node_id);
}

/* ================================================================
   最终哈希混合：Avalanche效果确保每一位输入影响所有输出位
   使用 MurmurHash3 finalizer
   ================================================================ */
static uint32_t avalanche_mix(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85EBCA6BUL;
    h ^= h >> 13;
    h *= 0xC2B2AE35UL;
    h ^= h >> 16;
    return h;
}

static uint32_t generate_node_id(void)
{
    uint32_t e_uid     = entropy_uid();
    uint32_t e_ob      = entropy_option_bytes();
    uint32_t e_adc     = entropy_adc_noise();
    uint32_t e_timing  = entropy_startup_timing();
    
    /* 分层混合，保证每个熵源都有贡献 */
    uint32_t stage1 = avalanche_mix(e_uid    ^ e_ob);
    uint32_t stage2 = avalanche_mix(e_adc    ^ e_timing);
    uint32_t final  = avalanche_mix(stage1   ^ stage2);
    
    /* 
     * 若UID全零（克隆片批次），则不将stage1纳入最终权重
     * 而是用ADC+时序熵作为主要来源，避免退化 
     */
    if (e_uid == 0) {
        final = avalanche_mix(e_adc ^ e_timing ^ e_ob ^ 0xDEADBEEFUL);
    }
    
    /* 保证最终值有效 */
    if (final == 0 || final == 0xFFFFFFFFUL) {
        final = avalanche_mix(e_adc ^ 0xCAFEBABEUL);
    }
    
    return final;
}

/* ================================================================
   公开接口
   ================================================================ */

/**
 * @brief  初始化节点ID（在 Initial_Timer3() 之后调用）
 *         首次上电生成并固化，后续直接从Flash读取
 */
void node_id_init(void)
{
    if (s_initialized) return;
    
    /* 尝试从Flash读取已有ID */
    if (flash_read_node_id(&s_node_id)) {
        s_initialized = 1;
        return;
    }
    
    /* 首次生成 */
    s_node_id = generate_node_id();
    
    /* 写入Flash（若写入失败，本次使用内存中的值，下次重新生成） */
    flash_write_node_id(s_node_id);
    
    s_initialized = 1;
}

/**
 * @brief  获取本节点唯一ID
 * @return 32位节点ID，初始化后永久固定
 */
uint32_t node_id_get(void)
{
    return s_node_id;
}