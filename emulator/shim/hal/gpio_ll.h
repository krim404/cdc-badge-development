/**
 * \file hal/gpio_ll.h (host shim) - the interrupt mask the firmware's edge
 * handlers set, routed to the virtual pin bank.
 */
#pragma once

#include "driver/gpio.h"

typedef struct {
    int unused;
} gpio_dev_t;

static gpio_dev_t GPIO __attribute__((unused));

static inline void gpio_ll_intr_disable(gpio_dev_t* hw, uint32_t pin)
{
    (void)hw;
    (void)gpio_intr_disable((gpio_num_t)pin);
}
