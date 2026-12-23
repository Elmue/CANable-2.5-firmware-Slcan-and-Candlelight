/*
    The MIT License
    Copyright (c) 2025 ElmueSoft / Nakanishi Kiyomaro / Normadotcom
    https://netcult.ch/elmue/CANable Firmware Update
    TODO: Check IRQ handling which seems wrong.
*/

#include "usb_interface.h"
#include "buffer.h"
#include "error.h"
#include "control.h"
#include "system.h"
#include "utils.h"

// ----- Globals
extern eUserFlags GLB_UserFlags[CHANNEL_COUNT];

// ----- Member
cdc_tx_buf  buf_cdc_tx = {0};
cdc_rx_buf  buf_cdc_rx = {0};
can_tx_buf  buf_can_tx[CHANNEL_COUNT] = {0};
char        slcan_cmd [SLCAN_MTU + 1];  // add terminating zero
uint8_t     slcan_cmd_len = 0;
bool        report_overflow = true; // enable reporting buffer overflows

// ----- Private Methods
int32_t buf_frame_to_ascii(uint8_t *buf, bool b_TX, FDCAN_RxHeaderTypeDef* rx_header, uint8_t* frame_data);

void buf_init()
{
    buf_cdc_tx.head = 1;
}

void buf_drop_can_packets(uint8_t channel)
{
    buf_clear_fifos(channel, true, false);
}

void buf_clear_fifos(uint8_t channel, bool clear_can, bool clear_host)
{
    can_tx_buf* txbuf = &buf_can_tx[channel];
    
    txbuf->tail = txbuf->head;
    txbuf->send = txbuf->head;
    txbuf->full = false;
}

// Receive the next USB OUT transfer into data[head] if a free buffer exists.
// Otherwise the endpoint NAKs and the host waits until buf_process() has freed a buffer.
// Called from the USB interrupt or with interrupts disabled.
void buf_cdc_rx_next()
{
    if (buf_cdc_rx.receiving || (buf_cdc_rx.head + 1) % BUF_CDC_RX_NUM_BUFS == buf_cdc_rx.tail)
        return;

    buf_cdc_rx.receiving = true;
    USBD_CDC_SetRxBuffer((uint8_t *)buf_cdc_rx.data[buf_cdc_rx.head]);
    USBD_CDC_ReceivePacket();
}

// This function is called approx 100 times in one millisecond from the main loop
void buf_process(uint8_t channel, uint32_t tick_now)
{
    // ------ Receive CDC data from host (USB OUT) -----
    
    // The buffer that is currently being received is parsed already before the transfer completes,
    // because the host does not terminate a transfer that is a multiple of 64 bytes (Linux cdc_acm sends no ZLP).
    system_disable_irq();
    uint32_t rx_tail   = buf_cdc_rx.tail;
    bool     committed = rx_tail != buf_cdc_rx.head;
    uint32_t rx_avail  = committed ? buf_cdc_rx.msglen[rx_tail] : (buf_cdc_rx.receiving ? USBD_CDC_GetRxCount() : 0);
    system_enable_irq();

    // Max 64 characters per call, so the main loop stays fast enough to refill the CAN Tx FIFO in time.
    uint32_t rx_end = MIN(rx_avail, buf_cdc_rx.pos + 64);
    for (; buf_cdc_rx.pos < rx_end; buf_cdc_rx.pos ++)
    {
        char chr = buf_cdc_rx.data[rx_tail][buf_cdc_rx.pos];
        if (chr == '\r')
        {
            // parse the command copied to slcan_cmd
            control_parse_command(slcan_cmd, slcan_cmd_len, slcan_cmd_len > SLCAN_MTU);
            slcan_cmd_len = 0;
            continue;
        }
        
        // load slcan_cmd with next command until carriage return
        if (slcan_cmd_len <= SLCAN_MTU)
            slcan_cmd[slcan_cmd_len] = chr;

        slcan_cmd_len ++;
    }

    // Move on to next buffer and receive again if the endpoint was stopped because all buffers were full.
    if (committed && buf_cdc_rx.pos >= rx_avail)
    {
        system_disable_irq();
        buf_cdc_rx.tail = (rx_tail + 1) % BUF_CDC_RX_NUM_BUFS;
        buf_cdc_rx.pos  = 0;
        buf_cdc_rx_next();
        system_enable_irq();
    }

    // ------ Send CDC data to host (USB IN) -----
    
    uint32_t new_head = (buf_cdc_tx.head + 1) % BUF_CDC_TX_NUM_BUFS;
    if (new_head != buf_cdc_tx.tail)
    {
        if (buf_cdc_tx.msglen[buf_cdc_tx.head] > 0)
        {
            buf_cdc_tx.head = new_head;      // advance head
            buf_cdc_tx.msglen[new_head] = 0; // reset data
            report_overflow = true;          // enable buffer overflow report
        }
    }
    
    system_disable_irq();
    uint32_t new_tail = (buf_cdc_tx.tail + 1) % BUF_CDC_TX_NUM_BUFS;
    if (new_tail != buf_cdc_tx.head)
    {
        if (CDC_Transmit_FS((uint8_t *)buf_cdc_tx.data[new_tail], buf_cdc_tx.msglen[new_tail]) == USBD_OK)
        {
            buf_cdc_tx.tail = new_tail;
        }
    }
    system_enable_irq();
    
    // ------ Process CAN transmit buffer (send CAN packets) -----
    
    can_tx_buf* txbuf = &buf_can_tx[channel];
    while ((txbuf->send != txbuf->head || txbuf->full) && can_is_tx_fifo_free(channel))
    {
        // Transmit can frame
        can_send_packet(channel, &txbuf->header[txbuf->send], txbuf->data[txbuf->send]);
        
        // At this point the Tx packet is in the CAN Tx FIFO, but it has not yet been transmitted to CAN bus.

        txbuf->send = (txbuf->send + 1) % BUF_CAN_TXQUEUE_LEN;
        txbuf->tail = (txbuf->tail + 1) % BUF_CAN_TXQUEUE_LEN;
        txbuf->full = false;
    }
    
    // report buffer full always --> Rx + Tx LED are permanently ON
    if (txbuf->full)
        error_assert(channel, APP_CanTxOverflow, false);
}

// Enqueue data for transmission over USB CDC to host 
bool buf_enqueue_cdc(uint8_t channel, char* buf, uint16_t len)
{
    // +1 for channel identidier that is added below   
    bool has_space = buf_cdc_tx.msglen[buf_cdc_tx.head] + len + 1 < BUF_CDC_TX_BUF_SIZE;
    if (!has_space) 
    {
        if (report_overflow)
        {
            report_overflow = false; // otherwise the error is reported multiple times
            error_assert(channel, APP_UsbInOverflow, true); // CAN traffic is faster than USB transfer -> report once immediately
        }
        return false;
    }

    char* cdc_data = &buf_cdc_tx.data[buf_cdc_tx.head][buf_cdc_tx.msglen[buf_cdc_tx.head]];

#if CHANNEL_COUNT > 1
    if (channel > 0)
    {
        // store channel identidier character        
        cdc_data[0] = (channel > 1) ? '$' : '&';
        cdc_data ++;
        buf_cdc_tx.msglen[buf_cdc_tx.head] ++;
    }
#endif

    // copy data
    memcpy(cdc_data, buf, len);
    buf_cdc_tx.msglen[buf_cdc_tx.head] += len;
    return true;
}

// ================================= To CAN ======================================

// Enqueue a Tx packet to be sent to CAN bus
eFeedback buf_store_tx_packet(uint8_t channel, FDCAN_TxHeaderTypeDef* tx_header, uint8_t* tx_data)
{
    eFeedback e_Feedback = can_is_tx_allowed(channel);
    if (e_Feedback != FBK_Success)
        return e_Feedback; // not open, silent mode, bus OFF
    
    can_tx_buf* txbuf = &buf_can_tx[channel];
    if (txbuf->full)
    {
        error_assert(channel, APP_CanTxOverflow, true);
        return FBK_TxBufferFull;
    }
    
    memcpy(&txbuf->header[txbuf->head], tx_header, sizeof(FDCAN_TxHeaderTypeDef));
    memcpy( txbuf->data  [txbuf->head], tx_data,   CAN_MAX_DATALEN);
    
    // Increment the head pointer
    txbuf->head = (txbuf->head + 1) % BUF_CAN_TXQUEUE_LEN;
    if (txbuf->head == txbuf->tail) 
        txbuf->full = true;
    
    return FBK_Success;
}

// ================================== To Host ======================================

// a RX packet has been received from CAN bus or a Tx Packet has been successfully sent to CAN bus
// rx_data is a 64 byte buffer with the received / sent data bytes
void buf_store_rx_packet(uint8_t channel, FDCAN_RxHeaderTypeDef* rx_header, uint8_t* rx_data)
{
    char buf[SLCAN_MTU];
    if (rx_header->FDFormat == FDCAN_CLASSIC_CAN)
    {
        if (rx_header->RxFrameType == FDCAN_REMOTE_FRAME) buf[0] = 'r'; // 'R' for 29 bit (remote frame)
        else                                              buf[0] = 't'; // 'T' for 29 bit (FDCAN_DATA_FRAME)
    }
    else // CAN FD (remote frames do not exist in CAN FD)
    {
        if (rx_header->BitRateSwitch == FDCAN_BRS_ON)     buf[0] = 'b'; // Frame with BRS enabled  'B' for 29 bit
        else                                              buf[0] = 'd'; // Frame with BRS disabled 'D' for 29 bit
    }

    uint8_t id_len = 3;    
    if (rx_header->IdType == FDCAN_EXTENDED_ID)
    {
        id_len = 8;        
        buf[0] -= 32; // make uppercase for 29 bit ID
    }
    
    // Add identifier 
    uint32_t ident = rx_header->Identifier;    
    for (uint8_t j = id_len; j > 0; j--)
    {
        buf[j] = utils_nibble_to_ascii(ident & 0xF);
        ident >>= 4;
    }
    uint8_t pos = 1 + id_len;
    
    // Add DLC
    uint32_t dlc_code = rx_header->DataLength;
    buf[pos++]        = utils_nibble_to_ascii(dlc_code);

    // Add data bytes (not for remote frames)
    if (rx_header->RxFrameType != FDCAN_REMOTE_FRAME)
    {
        int8_t byte_count = utils_dlc_to_byte_count(dlc_code); // returns -1 if invalid
        for (uint8_t j = 0; j < byte_count; j++)
        {
            buf[pos++] = utils_nibble_to_ascii(rx_data[j] >> 4);
            buf[pos++] = utils_nibble_to_ascii(rx_data[j] & 0x0F);
        }
    }
    
    if (GLB_UserFlags[channel] & USR_ReportESI) // Append ESI Error Passive status if enabled by the user
    {
        if (rx_header->FDFormat            == FDCAN_FD_CAN &&
            rx_header->ErrorStateIndicator == FDCAN_ESI_PASSIVE)
            buf[pos++] = 'S';
    }   

    buf[pos++] = '\r';
    buf_enqueue_cdc(channel, buf, pos);
}

// Send the same message marker to the host that has been sent4 with the Tx packet
void buf_store_tx_echo(uint8_t channel, FDCAN_TxEventFifoTypeDef* tx_event)
{
    char buf[10];
    sprintf(buf, "M%02X\r", (uint8_t)tx_event->MessageMarker);
    buf_enqueue_cdc(channel, buf, 4);
}
