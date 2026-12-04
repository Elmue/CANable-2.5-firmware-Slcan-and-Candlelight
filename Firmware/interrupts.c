/*
    The MIT License
    Copyright (c) 2025 ElmueSoft / Nakanishi Kiyomaro / Normadotcom
    https://netcult.ch/elmue/CANable Firmware Update
*/

#include "settings.h"
#include "interrupts.h"
#include "can.h"
#include "led.h"

extern PCD_HandleTypeDef PCD_Handle;

// Non maskable interrupt.
void NMI_Handler()
{
    while (1)
    {
    }
}

void HardFault_Handler()
{
    while (1)
    {
    }
}

void MemManage_Handler()
{
    while (1)
    {
    }
}

void BusFault_Handler()
{
    while (1)
    {
    }
}

void UsageFault_Handler()
{
    while (1)
    {
    }
}

// ---------------------------------------------------------------------

// System service call via SWI instruction.
void SVC_Handler()
{
}

void DebugMon_Handler()
{
}

// Pendable request for system service.
void PendSV_Handler()
{
}

// Handle SysTick interrupt
void SysTick_Handler()
{
    HAL_IncTick();
    HAL_SYSTICK_IRQHandler();
}

// ---------------------------------------------------------------------

// Handle Low Priority USB interrupts for STM32G4xx (Control, Bulk, Interrupt, Reset, Suspend, Wakeup, SOF)
void USB_LP_IRQHandler()
{
    HAL_PCD_IRQHandler(&PCD_Handle);
}

// Handle High Priority USB interrupts for STM32G4xx (Isochronous, not used)
void USB_HP_IRQHandler()
{
    HAL_PCD_IRQHandler(&PCD_Handle);
}

// Handle all USB interrupts for STM32G0xx
void USB_UCPD1_2_IRQHandler()
{
    HAL_PCD_IRQHandler(&PCD_Handle);
}

// ---------------------------------------------------------------------

// Handle FDCAN interrupts for STM32G4xx
// They read the hardware Rx FIFOs and the Tx Event FIFO into ring buffers (see can_irq_handler())
// ATTENTION: The channel number is not always the FDCAN number (e.g. BigTreeTech uses FDCAN2 for channel 0)
void FDCAN1_IT0_IRQHandler(void)
{
    can_irq_handler(FDCAN1);
}

#if defined(STM32G4xx) && defined(FDCAN2)
void FDCAN2_IT0_IRQHandler(void)
{
    can_irq_handler(FDCAN2);
}
#endif

#if defined(STM32G4xx) && defined(FDCAN3)
void FDCAN3_IT0_IRQHandler(void)
{
    can_irq_handler(FDCAN3);
}
#endif

// Handle FDCAN interrupts for STM32G0xx (one interrupt shared by TIM16, FDCAN1 and FDCAN2)
void TIM16_FDCAN_IT0_IRQHandler(void)
{
    can_irq_handler(FDCAN1);
#if defined(FDCAN2)
    can_irq_handler(FDCAN2);
#endif
}

