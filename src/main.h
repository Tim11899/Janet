#pragma once

// 1. Standard C Library Includes
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <stdlib.h>

// 2. Zephyr RTOS Core & System Includes
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/device.h>
// #include <zephyr/pm/pm.h>
// #include <zephyr/pm/device.h>
#include <date_time.h>

// 3. Zephyr Hardware Driver Includes
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/kvss/nvs.h>

// 4. Nordic nRF Modem & Cellular Subsystem Includes
#include <modem/nrf_modem_lib.h>
#include <nrf_modem_gnss.h>
#include <modem/lte_lc.h>
#include <modem/sms.h>
#include <zephyr/sys/reboot.h>
// #include <modem/location.h>
// #include <nrf_modem_at.h>

enum State
{
    boot,          // < Systemstart, HW-Init, SIM-Prüfung (Grün blinken 0,5 Hz)
    first_connect, // < Erstverbindung nach Start: Konfig-SMS empfangen/speichern
    sleep,         // < Deep-Sleep Ruhezustand (Modem aus, LEDs aus, Sensoren aktiv)
    alarm,         // < Schwellwert überschritten: Sofortiges Aufwachen & Alarm-SMS
    transport,     // < Transportmodus: Alarm deaktiviert (Rot blinken 0,5 Hz)
    message,       // < Zeitfenster/Taster: Mobilfunk aktiv, SMS verarbeiten (Grün dauerhaft)
    error          // < Hardware- oder SIM-Fehler (Rot dauerhaft)
};

enum WakeupReason
{
    none,         // < Kein Aufwachgrund
    scheduled,    // < Aufwachen durch geplante Zeit
    button_short, // < Aufwachen durch kurzen Tastendruck
    button_long,  // < Aufwachen durch langen Tastendruck
    threshold     // < Aufwachen durch Schwellwertüberschreitung
};

enum ThresholdReason
{
    none_thr,  // Kein Grund
    akku_thr,  // Akku leer
    shock_thr, // Erschütterung erkannt
    hall_thr   // nicht mehr befestigt
};

struct init_status
{
    bool led_ok;
    bool button_ok;
    bool hall_ok;
    bool hall_int_ok;
    bool shock_ok;
    bool shock_int_ok;
    bool akku_ok;
    bool flash_ok;
    bool gps_ok;
    bool sms_ok;
};

// Global Function Prototypes
// enum State main_get_state(); // Gibt den aktuellen State zurück

void main_set_state(enum State new_state); // Setzt den neuen State

enum WakeupReason main_get_wakeup_reason(); // Gibt den Grund für das Aufwachen aus dem Deep-Sleep zurück

void main_set_wakeup_reason(enum WakeupReason reason); // Setzt den Grund für das Aufwachen aus dem Deep-Sleep

enum ThresholdReason main_get_threshold_reason(); // Gibt den Grund für des Thresholds zurück

void main_set_threshold_reason(enum ThresholdReason reason); // Setzt den Grund für das Threshold

void trigger_system_wakeup();
