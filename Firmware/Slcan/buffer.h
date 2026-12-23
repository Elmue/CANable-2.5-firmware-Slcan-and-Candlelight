/*
    The MIT License
    Copyright (c) 2025 ElmueSoft / Nakanishi Kiyomaro / Normadotcom
    https://netcult.ch/elmue/CANable Firmware Update
*/

#pragma once
#include "can.h"
#include "usb_class.h"

// Maximum command buffer len (z/Z + frame 138 + timestamp 8 + ESI + \r + padding 16)
#define SLCAN_MTU (1 + 138 + 8 + 1 + 1 + 16) 

// *************** ATTENTION: Do not increase the following defines! **********************
// size of cdc_tx_buf  > 6.1  kB
// size of cdc_rx_buf  > 2.3  kB
// size of can_tx_buf  > 6.3  kB
// Total RAM usage alone in this class > 14.7 kB
// The STM32G431 has only 22 kB SRAM1 !

// CDC receive buffering  --> size > 2.3 kB RAM
#define BUF_CDC_RX_NUM_BUFS    4
// One transfer + space for one more packet that may arrive after the transfer completed, before the endpoint NAKs
#define BUF_CDC_RX_BUF_SIZE    (CDC_RX_XFER_SIZE + CDC_DATA_FS_MAX_PACKET_SIZE) // 512 + 64 = 576 byte

// CDC transmit buffering (packets + debug messages) --> size > 6 kB RAM
#define BUF_CDC_TX_NUM_BUFS    3
#define BUF_CDC_TX_BUF_SIZE    2048 // Set to 32 * 64 for max single packet size

// CAN transmit buffering --> size > 6.3 kB RAM
#define BUF_CAN_TXQUEUE_LEN    64   // Number of buffers allocated
#define CAN_MAX_DATALEN        64   // CAN maximum data length. Must be 64 for CAN FD.

// Receive buffering: circular buffer FIFO
// buf_cdc_rx is written in the interrupt handler CDC_Receive_FS() where ASCII characters are received
// when a Crarriage Return is found they are passed to control_parse_command()
typedef struct // size > 2.3 kB
{
	char     data  [BUF_CDC_RX_NUM_BUFS][BUF_CDC_RX_BUF_SIZE]; // size = 4 * 576 = 2.3 kB
	uint32_t msglen[BUF_CDC_RX_NUM_BUFS];                      // size = 4 * 4   = 16 byte
	uint32_t head;  // buffer that is being received (if receiving), written in the interrupt
	uint32_t tail;  // buffer that is being parsed, written in the main loop
	uint32_t pos;   // parse position in the tail buffer
	bool receiving; // the OUT endpoint is receiving into data[head]. If false the endpoint NAKs (flow control).
} cdc_rx_buf;

// Transmit buffering: triple buffers
// buf_cdc_tx is written in buf_enqueue_cdc() when the firmware sends ASCII characters to the host
typedef struct // size > 6.1 kB
{
	char     data  [BUF_CDC_TX_NUM_BUFS][BUF_CDC_TX_BUF_SIZE]; // size = 3 * 2048 = 6.1 kB
	uint32_t msglen[BUF_CDC_TX_NUM_BUFS];                      // size = 3 * 4    = 12 byte 
	uint32_t head; // init to 1
	uint32_t tail; // intt to 0
} cdc_tx_buf;

// Cirbuf structure for CAN TX frames
// written in control_parse_command() when a frame has been received from the host
typedef struct // size > 6.3 kB
{
    FDCAN_TxHeaderTypeDef header[BUF_CAN_TXQUEUE_LEN];   // Header buffer, size = 64 * 36 = 2.3 kB
    uint8_t  data[BUF_CAN_TXQUEUE_LEN][CAN_MAX_DATALEN]; // Data buffer,   size = 64 * 64 = 4.0 kB
    uint16_t head;                                       // Head pointer
    uint16_t send;                                       // Send pointer
    uint16_t tail;                                       // Tail pointer
    bool     full;                                       // Set this when we are full, clear when the tail moves one.
} can_tx_buf;

void      buf_init();
void      buf_process(uint8_t channel, uint32_t tick_now);
bool      buf_enqueue_cdc(uint8_t channel, char* buf, uint16_t len);
void      buf_clear_fifos(uint8_t channel, bool clear_can, bool clear_host);
void      buf_cdc_rx_next();
void      buf_drop_can_packets(uint8_t channel);
void      buf_store_tx_echo  (uint8_t channel, FDCAN_TxEventFifoTypeDef* tx_event);
eFeedback buf_store_tx_packet(uint8_t channel, FDCAN_TxHeaderTypeDef*    tx_header, uint8_t* tx_data);
void      buf_store_rx_packet(uint8_t channel, FDCAN_RxHeaderTypeDef*    rx_header, uint8_t* rx_data);

