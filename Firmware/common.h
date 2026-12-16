/*
    The MIT License
    Copyright (c) 2025 ElmueSoft / Nakanishi Kiyomaro / Normadotcom
    https://netcult.ch/elmue/CANable Firmware Update
*/

#pragma once

// ============================================================================================
// The following enums are used for Slcan and Candlelight

// If command feedback is enabled these error codes are sent to the host.
// This enum is used for Slcan and for Candlelight.
// Slcan sends errors as "#1\r" which means FBK_InvalidCommand.
// Candlelight sends errors with command ELM_ReqGetLastError.
typedef enum // sent as 8 bit
{
    FBK_RetString = 1,            // The reponse has already been sent over USB --> no additional feedback. This is used only internally.
    FBK_Success   = 2,            // Command successfully executed
    // --------------------------
    FBK_InvalidCommand    = '1',  // "#1" = The command is invalid
    FBK_InvalidParameter,         // "#2" = One of the parameters is invalid
    FBK_AdapterMustBeOpen,        // "#3" = The command cannot be executed before opening the adapter
    FBK_AdapterMustBeClosed,      // "#4" = The command cannot be executed after  opening the adapter
    FBK_ErrorFromHAL,             // "#5" = The HAL from ST Microelectronics has reported an error
    FBK_UnsupportedFeature,       // "#6" = The feature is not implemented or not supported by the board
    FBK_TxBufferFull,             // "#7" = Sending is not possible because the buffer is full (only Slcan)
    FBK_BusIsOff,                 // "#8" = Sending is not possible because the processor is blocked in the BusOff state
    FBK_NoTxInSilentMode,         // "#9" = Sending is not possible because the adapter is in Bus Monitoring mode
    FBK_BaudrateNotSet,           // "#:" = Opening the adapter is not possible if no baudrate has been set
    FBK_OptBytesProgrFailed,      // "#;" = Programming the Option Bytes failed
    FBK_ResetRequired,            // "#<" = The user must reconnect the USB cable or press the Reset button to enter boot mode
    FBK_ParamOutOfRange,          // "#=" = A paramter is outside the valid range
} eFeedback;

// --------------------

// If bus status is BUS_OFF both LED's (Rx + Tx) are permanently ON
// This status is controlled only by hardware
// Slcan sends this in the error report "EXXXXXXXX\r"
typedef enum // sent as 4 bit
{
    BUS_StatusActive     = 0x00, // operational  (must be zero because this is not an error)
    BUS_StatusWarning    = 0x10, // set in can.c (>  96 errors)
    BUS_StatusPassive    = 0x20, // set in can.c (> 128 errors)
    BUS_StatusOff        = 0x30, // set in can.c (> 248 errors)
} eErrorBusStatus;

// If any of these flags is set, both LED's (Rx + Tx) are permanently ON
// These flags are reset after sending them once to the host
// They are set again if the error is still present
// Slcan sends this in the error report "EXXXXXXXX\r"
// Candlelight sends this in a special error packet with a flag (legacy: CAN_ID_Error, ElmüSoft: MSG_Error)
typedef enum // sent as 8 bit
{
    APP_CanRxFail       = 0x01, // CAN packets arrive faster than the firmware can process them
    APP_CanTxFail       = 0x02, // trying to send while in silent mode, while bus off or adaper not open or invalid Tx packet or HAL error
    APP_CanTxOverflow   = 0x04, // a CAN packet could not be sent because the Tx FIFO + buffer are full (mostly because bus is passive).
    APP_UsbInOverflow   = 0x08, // a USB IN packet could not be sent because CAN traffic is faster than USB transfer.
    APP_CanTxTimeout    = 0x10, // a packet in the transmit FIFO was not acknowledged during 500 ms --> abort Tx and clear Tx buffer.
} eErrorAppFlags;

// --------------------

// This enum is limited to 16 bit because it must be transmitted in SETUP.wValue with ELM_ReqGetPinStatus (65535 possible pins).
typedef enum // 16 bit
{
    PINID_BOOT0 = 1,    // the pin BOOT0 can be disabled in the Option Bytes
//  PINID_xxxx          // future expansions of special pins are easily possible

    // -------- for developer boards ---------
    // ATTENTION: 
    // If you set a GPIO pin that is already used for CAN, LED or Terminator you get an error 'Invalid Parameter'.
    // If you set a GPIO pin that does not exist, you will get no error. The HAL from STM does not check for invalid pins.

    // GPIO Port A       GPIO Port B          GPIO Port C          GPIO Port D          GPIO Port E          GPIO Port F          GPIO Port G
    PINID_A_0  = 0x10,   PINID_B_0  = 0x20,   PINID_C_0  = 0x30,   PINID_D_0  = 0x40,   PINID_E_0  = 0x50,   PINID_F_0  = 0x60,   PINID_G_0  = 0x70,
    PINID_A_1  = 0x11,   PINID_B_1  = 0x21,   PINID_C_1  = 0x31,   PINID_D_1  = 0x41,   PINID_E_1  = 0x51,   PINID_F_1  = 0x61,   PINID_G_1  = 0x71,
    PINID_A_2  = 0x12,   PINID_B_2  = 0x22,   PINID_C_2  = 0x32,   PINID_D_2  = 0x42,   PINID_E_2  = 0x52,   PINID_F_2  = 0x62,   PINID_G_2  = 0x72,
    PINID_A_3  = 0x13,   PINID_B_3  = 0x23,   PINID_C_3  = 0x33,   PINID_D_3  = 0x43,   PINID_E_3  = 0x53,   PINID_F_3  = 0x63,   PINID_G_3  = 0x73,
    PINID_A_4  = 0x14,   PINID_B_4  = 0x24,   PINID_C_4  = 0x34,   PINID_D_4  = 0x44,   PINID_E_4  = 0x54,   PINID_F_4  = 0x64,   PINID_G_4  = 0x74,
    PINID_A_5  = 0x15,   PINID_B_5  = 0x25,   PINID_C_5  = 0x35,   PINID_D_5  = 0x45,   PINID_E_5  = 0x55,   PINID_F_5  = 0x65,   PINID_G_5  = 0x75,
    PINID_A_6  = 0x16,   PINID_B_6  = 0x26,   PINID_C_6  = 0x36,   PINID_D_6  = 0x46,   PINID_E_6  = 0x56,   PINID_F_6  = 0x66,   PINID_G_6  = 0x76,
    PINID_A_7  = 0x17,   PINID_B_7  = 0x27,   PINID_C_7  = 0x37,   PINID_D_7  = 0x47,   PINID_E_7  = 0x57,   PINID_F_7  = 0x67,   PINID_G_7  = 0x77,
    PINID_A_8  = 0x18,   PINID_B_8  = 0x28,   PINID_C_8  = 0x38,   PINID_D_8  = 0x48,   PINID_E_8  = 0x58,   PINID_F_8  = 0x68,   PINID_G_8  = 0x78,
    PINID_A_9  = 0x19,   PINID_B_9  = 0x29,   PINID_C_9  = 0x39,   PINID_D_9  = 0x49,   PINID_E_9  = 0x59,   PINID_F_9  = 0x69,   PINID_G_9  = 0x79,
    PINID_A_10 = 0x1A,   PINID_B_10 = 0x2A,   PINID_C_10 = 0x3A,   PINID_D_10 = 0x4A,   PINID_E_10 = 0x5A,   PINID_F_10 = 0x6A,   PINID_G_10 = 0x7A,
    PINID_A_11 = 0x1B,   PINID_B_11 = 0x2B,   PINID_C_11 = 0x3B,   PINID_D_11 = 0x4B,   PINID_E_11 = 0x5B,   PINID_F_11 = 0x6B,   PINID_G_11 = 0x7B,
    PINID_A_12 = 0x1C,   PINID_B_12 = 0x2C,   PINID_C_12 = 0x3C,   PINID_D_12 = 0x4C,   PINID_E_12 = 0x5C,   PINID_F_12 = 0x6C,   PINID_G_12 = 0x7C,
    PINID_A_13 = 0x1D,   PINID_B_13 = 0x2D,   PINID_C_13 = 0x3D,   PINID_D_13 = 0x4D,   PINID_E_13 = 0x5D,   PINID_F_13 = 0x6D,   PINID_G_13 = 0x7D,
    PINID_A_14 = 0x1E,   PINID_B_14 = 0x2E,   PINID_C_14 = 0x3E,   PINID_D_14 = 0x4E,   PINID_E_14 = 0x5E,   PINID_F_14 = 0x6E,   PINID_G_14 = 0x7E,
    PINID_A_15 = 0x1F,   PINID_B_15 = 0x2F,   PINID_C_15 = 0x3F,   PINID_D_15 = 0x4F,   PINID_E_15 = 0x5F,   PINID_F_15 = 0x6F,   PINID_G_15 = 0x7F,
} ePinID;

// 16 bit = 65536 possible operations
typedef enum // 16 bit
{
    // GPIO pins
    PINOP_OutLow = 0,   // Set pin to output in push/pull mode and status = Low   Output pins are not shortcut resistant, max 3.3 Volt!
    PINOP_OutHigh,      // Set pin to output in push/pull mode and status = High  Output pins are not shortcut resistant, max 3.3 Volt!
    PINOP_InNoPull,     // Set pin to input with no resistor (Tristate)
    PINOP_InPullDown,   // Set pin to input with pull Down resistor.
    PINOP_InPullUp,     // Set pin to input with pull Up resistor.
    
    // BOOT0 pin (option  bytes)
    PINOP_Disable,      // Disable pin
    PINOP_Enable,       // Enable  pin 
//  PINOP_xxxx          // future expansions are easily possible
} ePinOperation;

// ELM_ReqGetPinStatus (bit flags)
// The USB protocol does not allow to receive OUT data bytes from the host and return in the same SETUP request IN data bytes to the host.
// So we cannot receive the desired pin ID from the host and return the pin status in the data bytes.
// Therefore this command must receive the requested Pin ID in the SETUP packet in wValue (16 bit).
// Receive: SETUP.wValue = ePinID, Send: ePinStatus in 2 data bytes
typedef enum // 16 bit
{
    // GPIO pins    
    PINST_High    = 0x0001,  // GPIO pins: the pin is currently High.    If this bit is not set it is Low.
    
    // BOOT0 pin (option  bytes)    
    PINST_Enabled = 0x0002,  // BOOT0 pin: the pin is currently Enabled. If this bit is not set it is Disabled.
//  PINST_xxxx               // future expansions are easily possible    
} ePinStatus;
