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
    shock.h
    und Standard C Librarys

    wichtige prj.conf Einstellungen:
    CONFIG_LOG=y
    CONFIG_LOG_MODE_IMMEDIATE=n
    CONFIG_LOG_DEFAULT_LEVEL=3
    CONFIG_GPIO=y
    CONFIG_I2C=y

    Beim Accelerometer handelt es sich auch um einen I2C Sensor. Welcher neben VCC und GND zwei weitere Leitungen benötigt.
    siehe hall.c für weitere Infos.

    Der Sensor wird in der shock_init() funktion initialisiert. Dies geschieht über den I2C Bus.
    hierfür wurden die wichtigsten Register im Code hinterlegt. Außerdem wurden für jedes Register das optimale Bitmuster zum konfigurieren hinterlegt.

    Ein Interrupt Pin des Sensors wird benötigt es wurde sich für Interrupt Pin 1 entschieden

    Wie auch beim Hall-Effekt-Sensor wird zum Register auslesen der burst_read Befehl benutzt.
    Der größte Unterschied hier jedoch ist das im Register CTRL_3G das Bit zum automatischen inkrementieren des Registers gesetzt werden muss.

    Um die ganzen Daten auszugeben wurden die roh Daten laut Datenblatt umgerechnet.

    Da jetzt noch nicht feststeht wie der Sensor im Gehäuse platziert wird müssen eventuell die Achsen angepasst werden.

    Das Gyroskop wurde aus Energiespargründen deaktiviert.

    Der Interrupt wurde so konfiguriert das dieser beim freien Fall ab ca. 20cm auslöst.

    Auch hier werden die Daten erst asgelesen wenn im STATUS_REG ein bestimmtes Bitmuster gesetzt ist (IS_READY).

    Eine Neigung um die Z-Achse (Yaw) ist nicht messbar da die g-Kräfte immer konstant bleiben.

*/

#pragma once

struct shock_data
{
    double roll;  // Neigung um die X-Achse in Grad
    double pitch; // Neigung um die Y-Achse in Grad
    double temp;  // Temperatur
};

int shock_init();

int shock_int_init();

int shock_read(struct shock_data *data);

int shock_set_sensitivity(uint8_t level);

int shock_int_enable(bool enable);

int shock_set_power(bool active);

