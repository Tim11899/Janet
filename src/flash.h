#pragma once

#include "gps.h"
#include <stdint.h>

#define SAMPLE_COUNT 100

struct flash_data
{
    uint8_t count; 
    uint8_t head;
    struct gps_data samples[SAMPLE_COUNT];
};

int flash_init();

int save_2_flash(struct gps_data *new_fix);

void print_flash();