/*
  ESP32-P4 Main Controller for Vibrant Motion Program
  with:
  Si24R1 2.4GHz Wireless Module
  ESP32-P4 Microcontroller (Waveshare ESP32-P4-WIFI6)

  Version 2.1.0, 260603

  Si24R1.cpp

  Copyright (c) 2025-2026 Vibrant Motion, the Project. All rights reserved.
*/

#include "Si24R1.h"
#include "print.h"
#include "rom/ets_sys.h" // For ets_delay_us

// Global SPI mutex
extern SemaphoreHandle_t g_spi_mutex;
extern TaskHandle_t rf_task_handle;

spi_device_handle_t g_spi_handle;

static void IRAM_ATTR si24r1_isr_handler(void* arg) {
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    if (rf_task_handle != NULL) {
        vTaskNotifyGiveFromISR(rf_task_handle, &xHigherPriorityTaskWoken);
        if (xHigherPriorityTaskWoken) {
            portYIELD_FROM_ISR();
        }
    }
}

void SI24R1_Init_SPI(void) {
    // Configure GPIOs for CE and CSN
    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_DISABLE;
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << CE_PIN) | (1ULL << CSN_PIN);
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
    gpio_config(&io_conf);
    
    gpio_set_level((gpio_num_t)CE_PIN, 0);
    gpio_set_level((gpio_num_t)CSN_PIN, 1);

    // Configure IRQ Pin
    gpio_config_t irq_conf = {};
    irq_conf.intr_type = GPIO_INTR_NEGEDGE;
    irq_conf.mode = GPIO_MODE_INPUT;
    irq_conf.pin_bit_mask = (1ULL << IRQ_PIN);
    irq_conf.pull_up_en = GPIO_PULLUP_ENABLE;
    irq_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&irq_conf);

    gpio_install_isr_service(0);
    gpio_isr_handler_add((gpio_num_t)IRQ_PIN, si24r1_isr_handler, NULL);

    spi_bus_config_t buscfg = {};
    buscfg.miso_io_num = SPI_MISO;
    buscfg.mosi_io_num = SPI_MOSI;
    buscfg.sclk_io_num = SPI_SCK;
    buscfg.quadwp_io_num = -1;
    buscfg.quadhd_io_num = -1;
    buscfg.max_transfer_sz = 64;

    spi_device_interface_config_t devcfg = {};
    devcfg.clock_speed_hz = 8 * 1000 * 1000; // <= 8MHz limit
    devcfg.mode = 0;                         // SPI mode 0
    devcfg.spics_io_num = -1;                // Handle CS manually
    devcfg.queue_size = 7;

    // Use SPI2_HOST for general SPI on ESP32
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &devcfg, &g_spi_handle));
}

uint8_t SPIx_ReadWriteByte(uint8_t data) {
    uint8_t rx_data;
    spi_transaction_t t = {};
    t.length = 8;
    t.tx_buffer = &data;
    t.rx_buffer = &rx_data;
    spi_device_polling_transmit(g_spi_handle, &t);
    return rx_data;
}

void SI24R1_Config(void) {
  gpio_set_level((gpio_num_t)CE_PIN, 0);

  // 基本配置
  SI24R1_Write_Reg(W_REGISTER | CONFIG, 0x0F);     // 开启CRC校验,开启接收模块
  SI24R1_Write_Reg(W_REGISTER | SETUP_RETR, 0x00); // 0次重发，不需要重传
  SI24R1_Write_Reg(W_REGISTER | FEATURE, 0x00);    // 关闭所有特性
  SI24R1_Write_Reg(W_REGISTER | EN_AA, 0x00);     // 不使能P0自动应答
  SI24R1_Write_Reg(W_REGISTER | EN_RXADDR, 0x01); // 使能P0数据通道
  SI24R1_Write_Reg(W_REGISTER | RF_CH, CHANNEL);  // 设置频道
  SI24R1_Write_Reg(W_REGISTER | RF_SETUP, 0x0F);  // 2Mbps, 0dBm

  // 设置地址
  SI24R1_Write_Buf(W_REGISTER | RX_ADDR_P0, (uint8_t *)RX_ADDRESS, 5);
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, (uint8_t *)TX_ADDRESS, 5);

  // 设置有效载荷长度
  SI24R1_Write_Reg(W_REGISTER | RX_PW_P0, PAYLOAD_SIZE);

  // 清除状态寄存器
  SI24R1_Write_Reg(W_REGISTER | STATUS, 0x70);

  // 清空FIFO
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  SPIx_ReadWriteByte(FLUSH_TX);
  gpio_set_level((gpio_num_t)CSN_PIN, 1);

  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  SPIx_ReadWriteByte(FLUSH_RX);
  gpio_set_level((gpio_num_t)CSN_PIN, 1);

  gpio_set_level((gpio_num_t)CE_PIN, 1);
}

// 读取寄存器
uint8_t SI24R1_Read_Reg(uint8_t reg) {
  uint8_t value;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  SPIx_ReadWriteByte(reg & 0x1F);
  value = SPIx_ReadWriteByte(SI24R1_NOP);
  gpio_set_level((gpio_num_t)CSN_PIN, 1);
  xSemaphoreGive(g_spi_mutex);

  return value;
}

// 写入寄存器
uint8_t SI24R1_Write_Reg(uint8_t reg, uint8_t value) {
  uint8_t status;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  status = SPIx_ReadWriteByte(W_REGISTER | (reg & 0x1F));
  SPIx_ReadWriteByte(value);
  gpio_set_level((gpio_num_t)CSN_PIN, 1);
  xSemaphoreGive(g_spi_mutex);

  return status;
}

// 读取数据缓冲区
uint8_t SI24R1_Read_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    *pBuf++ = SPIx_ReadWriteByte(SI24R1_NOP);
  }
  gpio_set_level((gpio_num_t)CSN_PIN, 1);
  xSemaphoreGive(g_spi_mutex);

  return status;
}

// 写入数据缓冲区
uint8_t SI24R1_Write_Buf(uint8_t reg, uint8_t *pBuf, uint8_t len) {
  uint8_t status;

  xSemaphoreTake(g_spi_mutex, portMAX_DELAY);
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  status = SPIx_ReadWriteByte(reg);
  while (len--) {
    SPIx_ReadWriteByte(*pBuf++);
  }
  gpio_set_level((gpio_num_t)CSN_PIN, 1);
  xSemaphoreGive(g_spi_mutex);

  return status;
}

// 检测Si24R1是否存在
uint8_t SI24R1_Check(void) {
  uint8_t buf[5] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE};
  uint8_t rbuf[5];

  // 写入测试数据
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, buf, 5);

  // 读取数据
  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, rbuf, 5);

  // 比较结果
  for (int i = 0; i < 5; i++) {
    if (buf[i] != rbuf[i]) {
      safe_print("Si24R1 check failed at byte ");
      safe_println("%d", i);
      return 1; // 检测失败
    }
  }

  return 0; // 检测成功
}

// 发送数据包
void SI24R1_TxPacket(uint8_t *txbuf) {
  // 写入数据
  SI24R1_Write_Buf(W_TX_PAYLOAD, txbuf, PAYLOAD_SIZE);

  // 启动发送（手册要求CE高电平至少10us）
  gpio_set_level((gpio_num_t)CE_PIN, 1);
  ets_delay_us(15); 
  gpio_set_level((gpio_num_t)CE_PIN, 0);

  uint64_t wait_start = esp_timer_get_time();
  while ((SI24R1_Read_Reg(STATUS) & TX_DS) == 0) {
    if (esp_timer_get_time() - wait_start > 500) { 
      break; 
    }
  }

  // 发射结束，清除发送完成标志
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
}


// 设置为接收模式
void SI24R1_RX_Mode(void) {
  gpio_set_level((gpio_num_t)CE_PIN, 0);

  // 配置为接收模式
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config |= 0x01; // PRIM_RX = 1
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 清空接收缓冲区
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  SPIx_ReadWriteByte(FLUSH_RX);
  gpio_set_level((gpio_num_t)CSN_PIN, 1);

  // 清除状态标志位
  SI24R1_Write_Reg(W_REGISTER | STATUS, RX_DR | TX_DS | MAX_RT);

  gpio_set_level((gpio_num_t)CE_PIN, 1);
  ets_delay_us(130);
}

// 设置为发送模式
void SI24R1_TX_Mode(void) {
  gpio_set_level((gpio_num_t)CE_PIN, 0);

  // 配置为发送模式
  uint8_t config = SI24R1_Read_Reg(CONFIG);
  config &= ~0x01; // PRIM_RX = 0
  SI24R1_Write_Reg(W_REGISTER | CONFIG, config);

  // 恢复TX_ADDR为初始广播地址
  SI24R1_Write_Buf(W_REGISTER | TX_ADDR, (uint8_t *)TX_ADDRESS, 5);

  // 清空发送缓冲区
  gpio_set_level((gpio_num_t)CSN_PIN, 0);
  SPIx_ReadWriteByte(FLUSH_TX);
  gpio_set_level((gpio_num_t)CSN_PIN, 1);

  // 清除状态标志  
  SI24R1_Write_Reg(W_REGISTER | STATUS, TX_DS | MAX_RT);
  ets_delay_us(20);
}

void SI24R1_Print_Status(uint8_t status) {
  safe_println("RX_DR:%s TX_DS:%s MAX_RT:%s RX_P_NO:%d TX_FULL:%s",
               (status & RX_DR) ? "1" : "0", (status & TX_DS) ? "1" : "0",
               (status & MAX_RT) ? "1" : "0", (status >> 1) & 0x07,
               (status & 0x01) ? "1" : "0");
}

void SI24R1_Print_Registers(void) {
  safe_println("CONFIG: 0x%02X", SI24R1_Read_Reg(CONFIG));
  safe_println("EN_AA: 0x%02X", SI24R1_Read_Reg(EN_AA));
  safe_println("EN_RXADDR: 0x%02X", SI24R1_Read_Reg(EN_RXADDR));
  safe_println("SETUP_RETR: 0x%02X", SI24R1_Read_Reg(SETUP_RETR));
  safe_println("RF_CH: 0x%02X", SI24R1_Read_Reg(RF_CH));
  safe_println("RF_SETUP: 0x%02X", SI24R1_Read_Reg(RF_SETUP));
  safe_println("STATUS: 0x%02X", SI24R1_Read_Reg(STATUS));
  safe_println("OBSERVE_TX: 0x%02X", SI24R1_Read_Reg(OBSERVE_TX));
  safe_println("FIFO_STATUS: 0x%02X", SI24R1_Read_Reg(FIFO_STATUS));

  uint8_t addr[5];
  SI24R1_Read_Buf(R_REGISTER | RX_ADDR_P0, addr, 5);
  safe_println("RX_ADDR_P0: %02X %02X %02X %02X %02X", addr[0], addr[1],
               addr[2], addr[3], addr[4]);

  SI24R1_Read_Buf(R_REGISTER | TX_ADDR, addr, 5);
  safe_println("TX_ADDR: %02X %02X %02X %02X %02X", addr[0], addr[1], addr[2],
               addr[3], addr[4]);

  safe_println("RX_PW_P0: 0x%02X", SI24R1_Read_Reg(RX_PW_P0));
}