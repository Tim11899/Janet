/*
    JANET Multi-Tracker
    led.c Steuerung der LEDs
    erfolgreich getestet mit SDK Version 3.4.2 und nRF9151 DK Board 5.12.2026 Tim Schäfer

    wichtige Header-Dateien:
    zephyr/kernel.h
    zephyr/logging/log.h
    zephyr/devicetree.h
    zephyr/drivers/gpio.h
    led.h
    und Standard C Librarys

    wichtige prj.conf Einstellungen:
    CONFIG_LOG=y
    CONFIG_LOG_MODE_IMMEDIATE=n
    CONFIG_LOG_DEFAULT_LEVEL=3
    CONFIG_GPIO=y

    Wie auch bei button.c wurden hier die LEDs über ein Devicetree Alias angesprochen dies dient zur späteren Änderung für externe LEDs an anderen GPIO Pins.

    Zur abstraktisierung wurde eine Enumeration erstellt um die LEDs über eine logische ID anzusprechen.
    Und um das einstellen des Leuchtverhaltens der LEDs leichter zu machen wurden die Funktionen led_on(), led_blink() und led_off() erstellt
    diese benötigen als Übergabeparameter die LED ID aus der Enumeration 
    und bei led_blink() zusätzlich ein Zeitintervall in Millisekunden welches der Halbe Periodendauer entspricht. (z.B. 500ms = 1Hz)

    Das blinken geschieht über ein Delayable Work Item welches sich selbst rekursiv aufruft solange das Intervall >0 ist.
    Dies passiert im Hintergrund damit der uC in Vordergrund wichtigere Tasks erledigen kann.

    Damit sind beide LEDs über die selben Funktionen ansprechbar so kann und redundanter Code vermieden werden.

    Um die LEDs zu initialisieren wurde die led_init() Funktion erstellt. Dies prüft ob der GPIO rictig konfiguriert wurde.
*/

#pragma once

enum led_id
{
    LED_RT,
    LED_GN,
    LED_ALL
};

int led_init();

int led_on(enum led_id led);

int led_off(enum led_id led);

int led_blink(enum led_id led, int interval_ms);