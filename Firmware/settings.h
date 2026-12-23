/*
    The MIT License
    Copyright (c) 2025 ElmueSoft / Nakanishi Kiyomaro / Normadotcom
    https://netcult.ch/elmue/CANable Firmware Update
*/

#pragma once

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include "common.h"

// Two helper macros because the precompiler is not able to conacatenate a string with a constant
#define STR_HELPER(x) #x
#define STR(x) STR_HELPER(x)

// ============================================================================================
// MCU_SERIE is defined in the Makefile

#if defined(STM32G4xx)
    #include "stm32g4xx.h"
    #include "stm32g4xx_hal.h"
#elif defined(STM32G0xx)
    #include "stm32g0xx.h"
    #include "stm32g0xx_hal.h"
#else
    #error "MCU_SERIE not implemented"
#endif

// ============================================================================================
// TARGET_BOARD is defined in Makefile

// NOTE:
// Some boards use the ADM 3050 CAN transceiver chip which supports CAN baudrates up to 12 Mbaud.
// But MAX_CAN_BAUDRATE is always <= 10 MBaud because the processor running at 160 MHz cannot generate this baudrate.

#if defined(Multiboard)

    // MKS Makerbase + Walfront + DSD Tech + Jhoinrch before 2026 use default settings and there is no quartz.
    #define MAX_CAN_BAUDRATE    10 // Makerbase supports 10 Mbaud, Walfront and DS-Tech only 5 Mbaud.
    // -------------------
    #define ALLOW_DISABLE_BOOT0 1  // Allow to disable pin BOOT0

#elif defined(Jhoinrch)

    // Jhoinrch puts a 25 MHz quartz on all their boards since 2026
    #define MAX_CAN_BAUDRATE    10  // The CAN transceiver chip is an ADM 3050, see NOTE above.
    // -------------------
    #define ALLOW_DISABLE_BOOT0 1   // Allow to disable pin BOOT0

#elif defined(OpenlightLabs)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "Openlight Labs"
    // -------------------
    // OpenlightLabs has the Tx LED at pin B11
    #define LED_TX_PINS         GPIO_PIN_11
    #define LED_TX_PORTS        GPIOB
    // -------------------
    #define MAX_CAN_BAUDRATE    5  // CAN transceiver chip TJA 1051 limits to 5 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 1  // Allow to disable pin BOOT0
    
#elif defined(MakerbaseV25)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "MKS Makerbase V2.5"
    // -------------------
    // The MKS Makerbase V2.5 has a 8 MHz quartz
    #define MAX_CAN_BAUDRATE    10 // The CAN transceiver chip is an ADM 3050, see NOTE above.
    // -------------------
    // The CAN transceiver / BOOT0 isolation buffer is enabled by pulling PB7 low at firmware start.
    #define CAN_TRX_ENABLE_PIN  GPIO_PIN_7
    #define CAN_TRX_ENABLE_PORT GPIOB
    #define CAN_TRX_ENABLE_ON   GPIO_PIN_RESET
    // -------------------
    // This board has a more intelligent hardware design than most boards with the STM32G431 (see diagram).
    // The shared processor pin CAN RXD + BOOT0 is held low by hardware to avoid entering BOOT mode when USB power is connected.
    // The firmware must enable the CAN transceiver chip by switching processor pin PB7 to low.
    #define ALLOW_DISABLE_BOOT0 0    

#elif defined(OleksiiSolo)

    // Maximum 24 characters!
    // This board has a severe hardware misdesign: It ALWAYS starts in Boot mode if the optioon bytes do not disable pin BOOT0.
    #define ADAPTER_NAME        "Oleksii Solo"
    // -------------------
    // Oleksii puts a 8 MHz quartz on the single channel board.
    #define LED_TX_PINS         GPIO_PIN_5
    #define LED_TX_PORTS        GPIOA
    #define LED_RX_PINS         GPIO_PIN_6
    #define LED_RX_PORTS        GPIOA
    // -------------------
    #define LED_MODE            GPIO_MODE_OUTPUT_PP
    #define LED_ON              GPIO_PIN_SET             // The LED's cathode is connected to ground
    #define LED_OFF             GPIO_PIN_RESET
    // -------------------
    #define MAX_CAN_BAUDRATE    5  // CAN transceiver chip TJA 1044 limits to 5 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 1  // Allow to disable pin BOOT0 (indispensable for correct operation)

#elif defined(OleksiiDual)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "Oleksii Dual"
    // -------------------
    // Oleksii puts a 8 MHz quartz on the dual channel board.
    // The board has 2 CAN connectors and creates 2 independent Candlelight USB interfaces with endpoints 81, 02, 83, 04.
    // This board has a severe hardware misdesign: It ALWAYS starts in Boot mode if the optioon bytes do not disable pin BOOT0.
    #define CHANNEL_COUNT       2
    // ------------------------------------------------------------
    //                          Channel 1:               Channel 2:
    #define CAN_INTERFACES      FDCAN1,                  FDCAN2
    #define CAN_PINS            GPIO_PIN_8 | GPIO_PIN_9, GPIO_PIN_5 | GPIO_PIN_6 // CANFD Tx, Rx pins
    #define CAN_PORTS           GPIOB,                   GPIOB                   // CANFD Port
    #define CAN_ALTERNATES      GPIO_AF9_FDCAN1,         GPIO_AF9_FDCAN2         // switch pin multiplexer to CAN module
    // -------------------
    #define LED_TX_PINS         GPIO_PIN_5,              GPIO_PIN_3
    #define LED_TX_PORTS        GPIOA,                   GPIOA
    #define LED_RX_PINS         GPIO_PIN_6,              GPIO_PIN_4
    #define LED_RX_PORTS        GPIOA,                   GPIOA
    // ------------------------------------------------------------
    #define LED_MODE            GPIO_MODE_OUTPUT_PP
    #define LED_ON              GPIO_PIN_SET             // The LED's cathode is connected to ground
    #define LED_OFF             GPIO_PIN_RESET
    // -------------------
    #define MAX_CAN_BAUDRATE    5  // CAN transceiver chip TJA 1044 limits to 5 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 1  // Allow to disable pin BOOT0 (indispensable for correct operation)
   
#elif defined(WeActStudioV1)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "WeAct Studio v1"
    // -------------------
    // The WeActStudio USB2CANFD v1 has a STM32G0B1 processor and a 16 MHz quartz.
    // Read the manual about this crippled board!
    #define CHANNEL_COUNT       1
    #define CAN_INTERFACES      FDCAN1
    #define CAN_PINS            GPIO_PIN_8 | GPIO_PIN_9  // Rx = PB8, Tx = PB9
    #define CAN_PORTS           GPIOB                    // Port B
    #define CAN_ALTERNATES      GPIO_AF3_FDCAN1          // switch pin 8,9 multiplexer to CAN module
    // -------------------
    #define LED_RX_PINS         GPIO_PIN_0 // green
    #define LED_RX_PORTS        GPIOA
    #define LED_TX_PINS         GPIO_PIN_1 // blue
    #define LED_TX_PORTS        GPIOA
    // The third LED is used by the WeAct firmware to show that the device is in firmware update mode.
    // But WeActStudio uses their own proprietary firmware updater which is CRAP and is erased when uploading this firmware.
    // The ElmueSoft firmware uses the third LED as Power LED to show that the firmware is running (Off in DFU mode)
    #define LED_PWR_PIN         GPIO_PIN_2 // red
    #define LED_PWR_PORT        GPIOA
    // -------------------
    #define MAX_CAN_BAUDRATE    5  // CAN transceiver chip SIT 1044 limits to 5 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 0  // Do not allow to disable pin BOOT0 (not required for this processor)

#elif defined(WeActStudioV2)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "WeAct Studio v2"
    // -------------------
    // The WeActStudio USB2CANFD v2 has a STM32G431 processor and a 16 MHz quartz.
    #define LED_RX_PINS         GPIO_PIN_0
    #define LED_RX_PORTS        GPIOA
    #define LED_TX_PINS         GPIO_PIN_1
    #define LED_TX_PORTS        GPIOA
    #define LED_PWR_PIN         GPIO_PIN_2 // see comment of WeActStudioV1
    #define LED_PWR_PORT        GPIOA
    // -------------------
    // This board has a more intelligent hardware design than most boards with the STM32G431 (see diagram).
    // The shared processor pin CAN RXD + BOOT0 is held low by hardware to avoid entering BOOT mode when USB power is connected.
    // The firmware must enable the CAN transceiver chip by switching processor pin PB7 to low.
    #define CAN_TRX_ENABLE_PIN  GPIO_PIN_7
    #define CAN_TRX_ENABLE_PORT GPIOB
    #define CAN_TRX_ENABLE_ON   GPIO_PIN_RESET
    // -------------------
    #define MAX_CAN_BAUDRATE    5  // CAN transceiver chip CA-IS2062A limits to 5 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 0  // Do not allow to disable pin BOOT0 (not required due to correct hardware design)

#elif defined(BigTreeTechU2C)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "Bigtreetech U2C v2"
    // -------------------
    // The BigTreeTech U2C v2 CAN adapter has a STM32G0B1 processor and a 8 MHz quartz.
    #define CHANNEL_COUNT       1
    #define CAN_INTERFACES      FDCAN2
    #define CAN_PINS            GPIO_PIN_5 | GPIO_PIN_6  // Rx = PB5, Tx = PB6
    #define CAN_PORTS           GPIOB                    // Port B
    #define CAN_ALTERNATES      GPIO_AF3_FDCAN2          // Switch pin 5,6 multiplexer to CAN module
    // -------------------
    // The board has no Tx/Rx LEDs
    #define LED_TX_PINS         -1
    #define LED_TX_PORTS        GPIOA // Dummy
    #define LED_RX_PINS         -1
    #define LED_RX_PORTS        GPIOA // Dummy
    // The blue "Status" LED is connected between PA13 and Ground.
    // After Reset it is ON by internal pull up resistor in the processor.
    // The firmware switches the Power LED output pin PA13 to Ground with LED_ON = GPIO_PIN_RESET (defined below)
    // The result is that that the Status LED will be ON in DFU mode and OFF in application mode.
    #define LED_PWR_PIN         GPIO_PIN_13
    #define LED_PWR_PORT        GPIOA
    // -------------------
    #define MAX_CAN_BAUDRATE    1  // CAN transceiver chip TJA 1050 limits to 1 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 0  // Do not allow to disable pin BOOT0 (not required for this processor)

#elif defined(DsdTechC32A)
    
    // Maximum 24 characters!
    #define ADAPTER_NAME        "DSD Tech C32A"
    // -------------------
    // DSD Tech puts a 25 MHz quartz on the SH-C32A
    #define LED_TX_PINS         GPIO_PIN_3  
    #define LED_TX_PORTS        GPIOA
    #define LED_RX_PINS         GPIO_PIN_4  
    #define LED_RX_PORTS        GPIOA
    // -------------------
    // This board has a more intelligent hardware design than most boards with the STM32G431.
    // The shared processor pin CAN RXD + BOOT0 is held low by hardware to avoid entering BOOT mode when USB power is connected.
    // The firmware must enable the CAN transceiver chip by switching processor pin PB7 to low.
    #define CAN_TRX_ENABLE_PIN  GPIO_PIN_7
    #define CAN_TRX_ENABLE_PORT GPIOB
    #define CAN_TRX_ENABLE_ON   GPIO_PIN_RESET
    // -------------------
    #define MAX_CAN_BAUDRATE    8   // CAN transceiver chip SIT 1462 limits to 8 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 0   // Do not allow to disable pin BOOT0 (not required due to correct hardware design)
    // -------------------
    // DSD Tech added an EEPROM chip which is useless. It is controlled over PA0, PA1, PA2 --> block these pins for GPIO access.
    #define PROTECTED_PINS      GPIO_PIN_0, GPIO_PIN_1, GPIO_PIN_2
    #define PROTECTED_PORTS     GPIOA,      GPIOA,      GPIOA

#elif defined(HopeDevelopment)

    // Maximum 24 characters!
    #define ADAPTER_NAME        "Hope Develop G474VET6"
    // -------------------
    // Hope puts a 8 MHz quartz on the triple channel board.
    // The board has 3 CAN connectors and creates 3 independent Candlelight USB interfaces with endpoints 81, 02, 83, 04, 85, 06.
    #define CHANNEL_COUNT       3
    // ---------------------------------------------------------------------------------------
    //                          Channel 1:               Channel 2:                 Channel 3:
    #define CAN_INTERFACES      FDCAN1,                  FDCAN2,                    FDCAN3
    #define CAN_PINS            GPIO_PIN_0 | GPIO_PIN_1, GPIO_PIN_12 | GPIO_PIN_13, GPIO_PIN_8 | GPIO_PIN_15, // CANFD Tx, Rx pins
    #define CAN_PORTS           GPIOD,                   GPIOB,                     GPIOA                     // CANFD Port
    #define CAN_ALTERNATES      GPIO_AF9_FDCAN1,         GPIO_AF9_FDCAN2,           GPIO_AF11_FDCAN3 // switch pin multiplexer to CAN module
    // -------------------
    // The board has only one LED per channel which flashes for Rx data and for Tx data
    #define LED_TX_PINS         GPIO_PIN_2,              GPIO_PIN_9,                GPIO_PIN_10
    #define LED_TX_PORTS        GPIOF,                   GPIOF,                     GPIOF
    #define LED_RX_PINS         GPIO_PIN_2,              GPIO_PIN_9,                GPIO_PIN_10
    #define LED_RX_PORTS        GPIOF,                   GPIOF,                     GPIOF
    // ----------------------------------------------------------------------------------------
    #define LED_MODE            GPIO_MODE_OUTPUT_PP
    #define LED_ON              GPIO_PIN_RESET           // The LED's anode is connected to +3.3V
    #define LED_OFF             GPIO_PIN_SET
    // -------------------
    #define MAX_CAN_BAUDRATE    5  // CAN transceiver chip TJA 1051 limits to 5 Mbaud
    // -------------------
    #define ALLOW_DISABLE_BOOT0 0  // Do not allow to disable pin BOOT0 (not required for this processor)
    // -------------------
    // The 55 pins on the two 30 pin headers and PA13,PA14 can be configured as GPIO pins.    
    // But the following pins are already used for other functions: (see diagram in subfolder Images)
    // PA9,PA10 --> USB to UART / PD8,PD9,PD10 --> RS485 bus / PE2,PE4,PE5,PE6 --> EEPROM
    #define PROTECTED_PINS      GPIO_PIN_9, GPIO_PIN_10, GPIO_PIN_8, GPIO_PIN_9, GPIO_PIN_10, GPIO_PIN_2, GPIO_PIN_4, GPIO_PIN_5, GPIO_PIN_6
    #define PROTECTED_PORTS     GPIOA,      GPIOA,       GPIOD,      GPIOD,      GPIOD,       GPIOE,      GPIOE,      GPIOE,      GPIOE

#else

    #error "TARGET_BOARD not implemented"

#endif


// ============================================================================================
// Load default settings if no board-specific settings are defined

// This is used in the USB descriptor and Candlelight board info / Slcan version info.
// Maximum 24 characters!
#ifndef ADAPTER_NAME
    #define ADAPTER_NAME        TARGET_BOARD
#endif

// -------------------------------- LED's ------------------------------------

// If a board has only one LED for Rx and Tx, set both to the same pin and port.

// Define single channel default: Tx LED is at pin A0   (Multiboard firmware and others)
#ifndef LED_TX_PINS
    #define LED_TX_PINS         GPIO_PIN_0  // MKS Makerbase: green, Jhoinrch: blue
    #define LED_TX_PORTS        GPIOA
#endif

// Define single channel default: Rx LED is at pin A15   (Multiboard firmware and others)
#ifndef LED_RX_PINS
    #define LED_RX_PINS         GPIO_PIN_15 // MKS Makerbase: blue, Jhoinrch: magenta
    #define LED_RX_PORTS        GPIOA
#endif

// Define default for most boards which have the LED's anode connected to +3.3V
// PP = Push/Pull, OD = Open Drain
#ifndef LED_MODE
    #define LED_MODE            GPIO_MODE_OUTPUT_PP
    #define LED_ON              GPIO_PIN_RESET
    #define LED_OFF             GPIO_PIN_SET
#endif

// ---------------------------- CAN Rx/Tx Pins -------------------------------

// Define single channel default for G4 processors: Use CAN interface 1 at PB8 and PB9
// (STUPID STM32G431 processor design where FDCAN1 and BOOT0 use the same pin)
#ifndef CHANNEL_COUNT
    #define CHANNEL_COUNT       1
    #define CAN_INTERFACES      FDCAN1
    #define CAN_PINS            GPIO_PIN_8 | GPIO_PIN_9 // Rx = PB8, Tx = PB9
    #define CAN_PORTS           GPIOB                   // Port B
    #define CAN_ALTERNATES      GPIO_AF9_FDCAN1         // switch pin 8,9 multiplexer to CAN module
#endif

// ------------------------------- Terminator --------------------------------

// Define default: no terminator pin available
// Some boards have a 120 Ohm termination resistor that can be enabled by a GPIO pin.
// If the board does not support this, TERMINATOR_PINS is set to -1
#ifndef TERMINATOR_PINS
    #if CHANNEL_COUNT == 1
        #define TERMINATOR_PINS     -1
        #define TERMINATOR_PORTS    GPIOA
    #elif CHANNEL_COUNT == 2
        #define TERMINATOR_PINS     -1,     -1
        #define TERMINATOR_PORTS    GPIOA,  GPIOA
    #elif CHANNEL_COUNT == 3
        #define TERMINATOR_PINS     -1,     -1,     -1
        #define TERMINATOR_PORTS    GPIOA,  GPIOA,  GPIOA
    #else
        #error "Invalid CHANNEL_COUNT"
    #endif
#endif

#ifndef TERMINATOR_MODE
    #define TERMINATOR_MODE     GPIO_MODE_OUTPUT_PP
    #define TERMINATOR_ON       GPIO_PIN_SET        // turn on termination resistor
    #define TERMINATOR_OFF      GPIO_PIN_RESET
#endif

// ------------------------------- USB Power ----------------------------------

// 0x00 = adapter power comes over USB cable
// 0x40 = adapter has own power supply (flag 'Self Powered' in bmAttributes in Configuration descriptor)
// 0xXX = any other value is invalid!
#ifndef USBD_SELF_POWERED
    #define USBD_SELF_POWERED   0x00
#endif




