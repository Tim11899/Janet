/*
        JANET Multi-Tracker
        akku.c Bereitstellung der Akkukapazität in Volt und Prozent
        erfolgreich getestet mit SDK Version 3.4.2 und nRF9151 DK Board 9.12.2026 Tim Schäfer

        wichtige Header-Dateien:
        zephyr/kernel.h
        zephyr/logging/log.h
        zephyr/devicetree.h
        zephyr/drivers/gpio.h
        <zephyr/drivers/adc.h>
        akku.h
        und Standard C Librarys

        wichtige prj.conf Einstellungen:
        CONFIG_LOG=y
        CONFIG_LOG_MODE_IMMEDIATE=n
        CONFIG_LOG_DEFAULT_LEVEL=3
        CONFIG_GPIO=y
        CONFIG_ADC=y
        CONFIG_ADC_ASYNC=y

        In der akku_init() funktion werden 2 Pins konfiguriert. Einaml der ADC dieser wird über die bereit gestellten Daten aus app.overlay konfiguriert.
        zephyr,gain = "ADC_GAIN_1_4";               // 1/4 Abschwächung für 0..2.4V Messbereich VDD + 0,3V = 3,6V maximal
        zephyr,reference = "ADC_REF_INTERNAL";      // Interne 0.6V Referenzspannung
        zephyr,acquisition-time = <ADC_ACQ_TIME(ADC_ACQ_TIME_MICROSECONDS,20)>; // Da der Spannungsteiler recht hochohmig ist
        zephyr,input-positive = <NRF_SAADC_AIN7>;   // Analoger Pin AIN7 (P0.20 auf nRF9151 DK Board)
        zephyr,resolution = <12>;   // 12 Bit Auflösung

        Dies muss später noch für das custom PCB angepasst werden.

        Der zweite Pin ist der Pin der später den Spannungsteiler einschaltet damit dieser weniger verluste verursacht.

        Die zweite wichtige Funktion ist die akku_read() funktion. Welche zuerst den Spannugsteiler einschaltet. Und dann einen Mittelwert bildet
        über eine zuvor definierte Anzahl an durchläufen. Nach der Messung wird der Spannungsteiler wieder ausgeschaltet.
*/

#pragma once

struct akku_data
{
    uint16_t voltage_mv;
    uint8_t percent;
};

int akku_init();

int akku_read(struct akku_data *data);
