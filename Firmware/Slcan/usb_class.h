/**
  ******************************************************************************
  * @file    usbd_cdc.h
  * @author  MCD Application Team
  * @brief   header file for the usbd_cdc.c file.
  ******************************************************************************
  * @attention
  *
  * <h2><center>&copy; Copyright (c) 2015 STMicroelectronics.
  * All rights reserved.</center></h2>
  *
  * This software component is licensed by ST under Ultimate Liberty license
  * SLA0044, the "License"; You may not use this file except in compliance with
  * the License. You may obtain a copy of the License at:
  *                      www.st.com/SLA0044
  *
  ******************************************************************************
*/

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include  "usb_ioreq.h"

#define CDC_IN_EP                                   0x81U  /* EP1 IN  for Rx data */
#define CDC_OUT_EP                                  0x02U  /* EP2 OUT for Tx data (double buffering needs its own endpoint number) */
#define CDC_NOTI_EP                                 0x83U  /* EP3 IN  for notification events */

#ifndef CDC_HS_BINTERVAL
    #define CDC_HS_BINTERVAL                        0x10U // 16 ms interrupt IN packets
#endif 

#ifndef CDC_FS_BINTERVAL
    #define CDC_FS_BINTERVAL                        0x10U // 16 ms interrupt IN packets
#endif 

// The count of USB interface descriptors declared in the configuration descriptor (also needed for error checking)
// IMPORTANT: All interface descriptors must have an ascending bInterfaceNumber: 0, 1, 2,...
// interface 0 = CDC Control --> 1 interrupt endpoint
// interface 1 = CDC Data    --> 2 bulk endpoints
#define USBD_INTERFACES_COUNT                       2

// CDC Endpoints parameters: you can fine tune these values depending on the needed baudrates and performance. 
// EMZ this is unused. Set to same as FS. Endpoint IN & OUT Packet size 
#define CDC_DATA_FS_MAX_PACKET_SIZE                 64U  // Endpoint IN & OUT Packet size for Full Speed
#define CDC_DATA_HS_MAX_PACKET_SIZE                 64U  // Endpoint IN & OUT Packet size for High Speed
#define CDC_NOTI_PACKET_SIZE                         8U  // Notification Endpoint Packet size 
#define CDC_RX_XFER_SIZE                           512U  // One OUT transfer: up to 8 packets, ends earlier with a short packet

#define USB_CDC_CONFIG_DESC_SIZE                    67U
#define CDC_DATA_HS_IN_PACKET_SIZE                  CDC_DATA_HS_MAX_PACKET_SIZE // High Speed
#define CDC_DATA_HS_OUT_PACKET_SIZE                 CDC_DATA_HS_MAX_PACKET_SIZE

#define CDC_DATA_FS_IN_PACKET_SIZE                  CDC_DATA_FS_MAX_PACKET_SIZE // Full Speed
#define CDC_DATA_FS_OUT_PACKET_SIZE                 CDC_DATA_FS_MAX_PACKET_SIZE

#define CDC_SEND_ENCAPSULATED_COMMAND               0x00U
#define CDC_GET_ENCAPSULATED_RESPONSE               0x01U
#define CDC_SET_COMM_FEATURE                        0x02U
#define CDC_GET_COMM_FEATURE                        0x03U
#define CDC_CLEAR_COMM_FEATURE                      0x04U
#define CDC_SET_LINE_CODING                         0x20U
#define CDC_GET_LINE_CODING                         0x21U
#define CDC_SET_CONTROL_LINE_STATE                  0x22U
#define CDC_SEND_BREAK                              0x23U

typedef struct
{
  uint32_t bitrate;
  uint8_t  format;
  uint8_t  paritytype;
  uint8_t  datatype;
} USBD_CDC_LineCodingTypeDef;

typedef struct _USBD_CDC_Itf
{
  int8_t (* Init)(void);
  int8_t (* DeInit)(void);
  int8_t (* Control)(uint8_t cmd, uint8_t *pbuf, uint16_t length);
  int8_t (* Receive)(uint8_t *Buf, uint32_t *Len);

} USBD_CDC_ItfTypeDef;

typedef struct
{
  uint32_t data[CDC_DATA_HS_MAX_PACKET_SIZE / 4U];      // Force 32 bit alignment
  uint8_t  CmdOpCode;
  uint8_t  CmdLength;
  uint8_t  *RxBuffer;
  uint8_t  *TxBuffer;
  uint32_t RxLength;
  uint32_t TxLength;

  __IO uint32_t TxState;
  __IO uint32_t RxState;
}
USBD_CDC_HandleTypeDef;

uint8_t  USBD_CDC_SetTxBuffer(uint8_t *pbuff, uint16_t length);
uint8_t  USBD_CDC_SetRxBuffer(uint8_t *pbuff);
uint8_t  USBD_CDC_ReceivePacket();
uint32_t USBD_CDC_GetRxCount();
void     USBD_CDC_PauseRx();
uint8_t  USBD_CDC_TransmitPacket();

bool               USBD_SetupStageRequest();
USBD_StatusTypeDef USBD_ConfigureEndpoints();

#ifdef __cplusplus
}
#endif

