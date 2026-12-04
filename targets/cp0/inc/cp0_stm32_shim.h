#pragma once
/* Opaque replacements for the STM32 types that leak into Flipper's furi_hal
 * headers. On CardputerZero these map to Linux resources (gpiochip lines,
 * spidev nodes, i2c-dev buses); see targets/cp0/furi_hal. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct Cp0GpioChip GPIO_TypeDef; /* a /dev/gpiochipN */
typedef struct Cp0SpiDev SPI_TypeDef; /* a /dev/spidevB.C */
typedef struct Cp0I2cDev I2C_TypeDef; /* a /dev/i2c-N */

/* Mirrors the fields of LL_SPI_InitTypeDef that matter for spidev. */
typedef struct {
    uint32_t Mode;
    uint32_t TransferDirection;
    uint32_t DataWidth;
    uint32_t ClockPolarity; /* 0 = low, 1 = high */
    uint32_t ClockPhase; /* 0 = 1st edge, 1 = 2nd edge */
    uint32_t NSS;
    uint32_t BaudRate; /* Hz on Linux */
    uint32_t BitOrder;
    uint32_t CRCCalculation;
    uint32_t CRCPoly;
} LL_SPI_InitTypeDef;

#define LL_RCC_MCO1_DIV_1  0u
#define LL_RCC_MCO1_DIV_2  1u
#define LL_RCC_MCO1_DIV_4  2u
#define LL_RCC_MCO1_DIV_8  3u
#define LL_RCC_MCO1_DIV_16 4u

/* Pin modes reported by LL_GPIO_GetPinMode (used by the CLI gpio command). */
#define LL_GPIO_MODE_INPUT     0u
#define LL_GPIO_MODE_OUTPUT    1u
#define LL_GPIO_MODE_ALTERNATE 2u
#define LL_GPIO_MODE_ANALOG    3u
uint32_t LL_GPIO_GetPinMode(GPIO_TypeDef* port, uint32_t pin);

/* Cortex-M DWT cycle counter, read-only emulation: every DWT->CYCCNT read
 * samples the monotonic clock at 64 ticks per microsecond. */
typedef struct {
    uint32_t CYCCNT;
} Cp0Dwt;
uint32_t cp0_cycle_count(void);
extern Cp0Dwt cp0_dwt_state;
static inline Cp0Dwt* cp0_dwt(void) {
    cp0_dwt_state.CYCCNT = cp0_cycle_count();
    return &cp0_dwt_state;
}
#define DWT (cp0_dwt())
