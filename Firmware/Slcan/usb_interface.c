  /*******************************************************************************
  * @file    usb_interface.c
  * @author  MCD Application Team
  * @brief   This file provides the CDC interface (virtual COM port).
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2015 STMicroelectronics.
  * All rights reserved.
  *
  * This software component is licensed by ST under Ultimate Liberty license
  * SLA0044, the "License"; You may not use this file except in compliance with
  * the License. You may obtain a copy of the License at: www.st.com/SLA0044
  *
  ******************************************************************************/

#include "usb_interface.h"
#include "buffer.h"
#include "error.h"
#include "system.h"

extern USBD_CDC_HandleTypeDef CDC_Handle;
extern cdc_tx_buf             buf_cdc_tx;
extern cdc_rx_buf             buf_cdc_rx;

static int8_t CDC_Init_FS(void);
static int8_t CDC_DeInit_FS(void);
static int8_t CDC_Control_FS(uint8_t cmd, uint8_t* pbuf, uint16_t length);
static int8_t CDC_Receive_FS(uint8_t* pbuf, uint32_t *Len);

USBD_CDC_ItfTypeDef USBD_InterfaceCallbacks =
{
    CDC_Init_FS,
    CDC_DeInit_FS,
    CDC_Control_FS,
    CDC_Receive_FS
};

// Initializes the CDC media low layer over the FS USB IP
static int8_t CDC_Init_FS(void)
{
    USBD_CDC_SetTxBuffer((uint8_t *)buf_cdc_tx.data[buf_cdc_tx.tail], 0);
    // USBD_CDC_Init() starts receiving into data[head] after this function
    buf_cdc_rx.head = 0;
    buf_cdc_rx.tail = 0;
    buf_cdc_rx.pos  = 0;
    buf_cdc_rx.receiving = true;
    USBD_CDC_SetRxBuffer((uint8_t *)buf_cdc_rx.data[buf_cdc_rx.head]);
    return (USBD_OK);
}

// DeInitializes the CDC media low layer
static int8_t CDC_DeInit_FS(void)
{
    return (USBD_OK);
}

/**
  * @brief  Manage the CDC class requests
  * @param  cmd: Command code
  * @param  pbuf: Buffer containing command data (request parameters)
  * @param  length: Number of data to be sent (in bytes)
  * @retval Result of the operation: USBD_OK if all operations are OK else USBD_FAIL
  */
static int8_t CDC_Control_FS(uint8_t cmd, uint8_t* pbuf, uint16_t length)
{
    switch (cmd)
    {
        case CDC_SEND_ENCAPSULATED_COMMAND:
            break;

        case CDC_GET_ENCAPSULATED_RESPONSE:
            break;

        case CDC_SET_COMM_FEATURE:
            break;

        case CDC_GET_COMM_FEATURE:
            break;

        case CDC_CLEAR_COMM_FEATURE:
            break;

  /*******************************************************************************/
  /* Line Coding Structure                                                       */
  /*-----------------------------------------------------------------------------*/
  /* Offset | Field       | Size | Value  | Description                          */
  /* 0      | dwDTERate   |   4  | Number |Data terminal rate, in bits per second*/
  /* 4      | bCharFormat |   1  | Number | Stop bits                            */
  /*                                        0 - 1 Stop bit                       */
  /*                                        1 - 1.5 Stop bits                    */
  /*                                        2 - 2 Stop bits                      */
  /* 5      | bParityType |  1   | Number | Parity                               */
  /*                                        0 - None                             */
  /*                                        1 - Odd                              */
  /*                                        2 - Even                             */
  /*                                        3 - Mark                             */
  /*                                        4 - Space                            */
  /* 6      | bDataBits  |   1   | Number Data bits (5, 6, 7, 8 or 16).          */
  /*******************************************************************************/
        case CDC_SET_LINE_CODING:
            break;

        case CDC_GET_LINE_CODING:
            pbuf[0] = (uint8_t)(115200);
            pbuf[1] = (uint8_t)(115200 >> 8);
            pbuf[2] = (uint8_t)(115200 >> 16);
            pbuf[3] = (uint8_t)(115200 >> 24);
            pbuf[4] = 0; // stop bits (1)
            pbuf[5] = 0; // parity (none)
            pbuf[6] = 8; // number of bits (8)
            break;

        case CDC_SET_CONTROL_LINE_STATE:
            // The hosts sets the lines DTR or RTS.
            break;

        case CDC_SEND_BREAK:
            break;
    }

    return (USBD_OK);
}

/**
  * @brief  Data received over USB OUT endpoint are sent over CDC interface
  *         through this function.
  *
  *         @note
  *         This function will block any OUT packet reception on USB endpoint
  *         until exiting this function. If you exit this function before transfer
  *         is complete on CDC interface (ie. using DMA controller) it will result
  *         in receiving more data while previous ones are still not sent.
  *
  * @param  Buf: Buffer of data to be received
  * @param  Len: Number of data received (in bytes)
  * @retval Result of the operation: USBD_OK if all operations are OK else USBD_FAIL
  */
static int8_t CDC_Receive_FS(uint8_t* Buf, uint32_t *Len)
{
    if (!buf_cdc_rx.receiving)
    {
        // With double buffering one more packet may already be in the second PMA buffer when the transfer completed.
        // The HAL appends it to the last buffer, which has space for one packet. 
        // USBD_CDC_PauseRx() has set xfer_len = 0, so the HAL completes here and the endpoint NAKs.
        // This can only happen while all buffers are full, so the last buffer is not being parsed now.
        uint32_t last = (buf_cdc_rx.head + BUF_CDC_RX_NUM_BUFS - 1) % BUF_CDC_RX_NUM_BUFS;
        buf_cdc_rx.msglen[last] = MIN(*Len, BUF_CDC_RX_BUF_SIZE);
        return USBD_OK;
    }

    buf_cdc_rx.msglen[buf_cdc_rx.head] = *Len;
    buf_cdc_rx.head      = (buf_cdc_rx.head + 1) % BUF_CDC_RX_NUM_BUFS;
    buf_cdc_rx.receiving = false;
    buf_cdc_rx_next();
    
    // If all buffers are full, do not receive. The endpoint NAKs until buf_process() frees a buffer.    
    if (!buf_cdc_rx.receiving)
        USBD_CDC_PauseRx();
    return USBD_OK;
}

uint8_t CDC_Transmit_FS(uint8_t* Buf, uint16_t Len)
{
    if (CDC_Handle.TxState != 0)
        return USBD_BUSY;

    USBD_CDC_SetTxBuffer(Buf, Len);
    return USBD_CDC_TransmitPacket();
}

