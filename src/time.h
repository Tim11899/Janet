#pragma once
#include <stdint.h>

struct time_data
{
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t utc_hour;
    bool is_dst; // Sommer Wintereit
    bool is_valid;
};

void time_init();
void set_time_utc(uint16_t year,uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second);
void set_time_unix(int64_t timestamp_secs);
int get_current_time(struct time_data *data);
void print_current_time();