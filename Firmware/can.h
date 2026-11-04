/*
    The MIT License
    Copyright (c) 2025 ElmueSoft / Nakanishi Kiyomaro / Normadotcom
    https://netcult.ch/elmue/CANable Firmware Update
*/

#pragma once

#include "settings.h"
#include "system.h"

// The user can define 8 mask filters for 11 bit or 29 bit packets
// The processor allows up to 28 standard filters and up to 8 extended filters.
// SRAMCAN_FLE_NBR cannot be used here because STM is so STUPID to define it in a *c file instead of a *h file.
#define MAX_HOST_FILTERS    8 

// Bridge filters are not handled in the processor --> no limitation 
#define MAX_BRIDGE_FILTERS  20

typedef enum
{
    Rec_Off,       // no bus recovery 
    Rec_Schedule,  // wait for delay interval to elapse
    Rec_Recover,   // recovery is in progress
} eRecover;

// Structure for CAN/FD bitrate configuration
typedef struct 
{
    uint32_t  Brp;  // bitrate prescaler
    uint32_t  Seg1; // segment 1 without sync before samplepoint
    uint32_t  Seg2; // segment 2 after samplepoint
    uint32_t  Sjw;  // synchronization jump width  
} can_bitrate_cfg;

typedef struct
{
    uint8_t  marker;
    uint8_t  data[64];
} tx_packet;

// The FDCAN of STM32G4 / STM32G0 has a fixed message RAM with only 3 elements in each Rx FIFO and in the Tx Event FIFO.
// The FDCAN interrupt moves the received packets and Tx events immediately into these larger ring buffers.
// can_process() in the main loop processes them later. The size must be a power of 2.
// One element of rx_ring needs 108 bytes RAM per channel, one element of tev_ring needs 40 bytes.
#if defined(STM32G473xx)
    #define CAN_RX_RING_SIZE    32 // 128 kB RAM
#else
    #define CAN_RX_RING_SIZE    16 // STM32G431: 32 kB RAM, STM32G0B1: 36 kB RAM (as configured in the linker script)
#endif
#define CAN_TEV_RING_SIZE        8 // Tx events (there are never more than 3 packets in the hardware Tx FIFO)

// A packet received in the FDCAN interrupt
typedef struct
{
    FDCAN_RxHeaderTypeDef header;  // header.RxTimestamp = system_get_timestamp() when the interrupt read the packet
    uint8_t               data[64];
    bool                  to_host; // true: from Rx FIFO 0 (passed the filters), false: from Rx FIFO 1 (rejected by the filters)
} can_rx_item;

typedef struct
{
    bool     enabled;   // active / inactive
    bool     block;     // block  / pass filter
    bool     extended;  // 11 bit / 29 bit ID
    uint8_t  dest_chan; // destination channel for packet forwarding
    uint32_t filter;
    uint32_t mask;     
} brg_filter;

typedef struct
{
    FDCAN_HandleTypeDef         handle;
    FDCAN_FilterTypeDef         host_filters[MAX_HOST_FILTERS];
    FDCAN_ProtocolStatusTypeDef cur_status; // current bus status
    can_bitrate_cfg             bitrate_nominal;
    can_bitrate_cfg             bitrate_data;

    bool is_open;
    bool termination_on; 
    bool bitrate_printed_once;
    bool delay_printed_once;
    
    eRecover recover_state;       // Bus Off recovery state
    uint32_t recover_due_time;    // the tick time when to start the recovery

    uint32_t std_filter_count;    // standard host filters
    uint32_t ext_filter_count;    // extended host filters
    uint32_t bit_count_total;     // for calculation of bus load, total count of all bits of all Rx messages converted to nominal baudrate
    uint32_t nom_bit_len_ns;      // for calculation of bus load, length of one nominal bit in ns (constant)
    uint8_t  old_busload_pct;     // for calculation of bus load, last reported percent value
    uint32_t busload_interval;    // for calculation of bus load, report interval in 100 ms steps
    uint32_t busload_counter;     // for calculation of bus load, incremented every 100 ms until busload_interval is reached
    uint32_t tdc_offset;          // for Transceiver Delay Compensation
    uint32_t last_tx_tick;        // for Transmit Timeout
    int      tx_pending;          // for Transmit Timeout

    // ----- Ring buffers: single producer = FDCAN interrupt, single consumer = can_process() in the main loop
    // The indexes are free running counters. Count = head - tail.
    can_rx_item              rx_ring [CAN_RX_RING_SIZE];
    FDCAN_TxEventFifoTypeDef tev_ring[CAN_TEV_RING_SIZE]; // tev_ring[].TxTimestamp = system_get_timestamp() in the interrupt
    __IO uint32_t rx_head;        // written only by the interrupt
    __IO uint32_t rx_tail;        // written only by can_process()
    __IO uint32_t tev_head;       // written only by the interrupt
    __IO uint32_t tev_tail;       // written only by can_process()
    __IO bool     ring_stalled;   // a ring was full, the interrupt has left packets in the hardware FIFO
    IRQn_Type     irqn;           // the FDCAN interrupt of this channel
    
    // ----- Bridge Filters
#if CHANNEL_COUNT > 1
    brg_filter bridge_filters[MAX_BRIDGE_FILTERS];
    bool       bridge_active;    
#endif
} can_class;

static inline uint32_t can_calc_baud(can_bitrate_cfg* bitrate)
{
    return (bitrate->Brp == 0) ? 0 : system_get_can_clock() / bitrate->Brp / (1 + bitrate->Seg1 + bitrate->Seg2);
}
// returns 875 for 87.5%
static inline uint32_t can_calc_sample(can_bitrate_cfg* bitrate)
{
    return 1000 * (1 + bitrate->Seg1) / (1 + bitrate->Seg1 + bitrate->Seg2);
}

void can_init();
eFeedback  can_open(uint8_t channel, uint32_t mode);
void       can_close_all();
void       can_close(uint8_t channel);
void       can_process(uint8_t channel, uint32_t tick_now);
void       can_timer_100ms();
void       can_send_packet(uint8_t channel, FDCAN_TxHeaderTypeDef* tx_header, uint8_t* tx_data);
eFeedback  can_set_bit_timing(uint8_t channel, bool set_data, uint32_t BRP, uint32_t Seg1, uint32_t Seg2, uint32_t Sjw);
eFeedback  can_enable_busload(uint8_t channel, uint32_t interval);
bool       can_set_termination(uint8_t channel, bool enable);
bool       can_get_termination(uint8_t channel, bool* enabled);
bool       can_is_any_open();
bool       can_is_open(uint8_t channel);
bool       can_is_passive(uint8_t channel);
bool       can_using_FD(uint8_t channel);
bool       can_using_BRS(uint8_t channel);
bool       can_is_tx_fifo_free(uint8_t channel);
eFeedback  can_is_tx_allowed(uint8_t channel);
eFeedback  can_add_host_filter(uint8_t channel, bool extended, uint32_t filter, uint32_t mask);
eFeedback  can_clear_host_filters(uint8_t channel);
eFeedback  can_set_bridge_filter(uint8_t src_channel, uint8_t dest_channel, uint8_t filter_index, bool enable, bool extended, bool block, uint32_t filter, uint32_t mask);
void       can_schedule_busoff_recovery(uint8_t channel, bool delay);
void       can_irq_handler(FDCAN_GlobalTypeDef* instance);

can_bitrate_cfg*     can_getBitrate(uint8_t channel, bool get_data);
FDCAN_HandleTypeDef* can_get_handle(uint8_t channel);


