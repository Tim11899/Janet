/*
    JANET Multi-Tracker
    temp.c Temperatur ermittlung innerhalb des Gehäuses
    erfolgreich getestet mit SDK Version 3.4.2 und nRF9151 DK Board 7.12.2026 Tim Schäfer

    wichtige Header-Dateien:
    zephyr/kernel.h
    zephyr/logging/log.h
    zephyr/devicetree.h
    zephyr/drivers/gpio.h
    zephyr/drivers/i2c.h
    zephyr/drivers/sensor.h
    temp.h
    und Standard C Librarys

    wichtige prj.conf Einstellungen:
    CONFIG_LOG=y
    CONFIG_LOG_MODE_IMMEDIATE=n
    CONFIG_LOG_DEFAULT_LEVEL=3
    CONFIG_GPIO=y
    CONFIG_I2C=y

    Es wird eine Funktion definiert die aus den gelesenen Temperaturdaten des Hall-Effekt-Sensors und des Accelerometers übergeben bekommt
    und in eine 3. übergebene Zeigervariable den Mittelwert speichert.

*/

#pragma once
#include "shock.h"
#include "hall.h"

int get_temp(double h_temp, double s_temp, double *avg_temp);