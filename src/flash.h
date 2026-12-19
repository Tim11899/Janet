#pragma once

#include "time.h"
#include <stdint.h>

#define DEVICE_NAME_MAX_LEN 32
#define PHONE_NUM_MAX_LEN 24
#define MAX_PHONE_NUMBERS 3

struct device_config
{
    uint32_t magic; // Pruefwert zur Erkennung gueltiger Flash-Daten

    // Allgemein & Kontakte
    char device_name[DEVICE_NAME_MAX_LEN];
    char phone_numbers[MAX_PHONE_NUMBERS][PHONE_NUM_MAX_LEN];

    // Alarm-Verhalten
    bool alarm_enabled; // Alarmmodus aktiv (true) oder deaktiviert (false)

    // Zeitplan (aus time.h)
    struct schedule_config schedule;

    // Einzelne Sensoren ein-/ausschalten
    bool shock_enabled; // Freifall-/Erschuetterungs-Erkennung
    bool slope_enabled; // Neigungserkennung
    bool hall_enabled;  // Magnetfeldsensor (Befestigung)
    bool temp_enabled;  // Temperaturueberwachung

    // Schwellwerte & Sensitivität
    uint8_t shock_sensitivity; // 1 = niedrig, 2 = mittel, 3 = hoch
    uint8_t accu_threshold;
    
};

int flash_init();

void config_set_default(struct device_config *cfg);
int save_config(const struct device_config *cfg);
int load_config(struct device_config *cfg);
void print_config(const struct device_config *cfg);
int reset_config();
