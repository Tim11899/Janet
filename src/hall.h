/*
    JANET Multi-Tracker
    hall.c Konfigurieren und auslesen des TMAG5273 Hall-Effekt-Sensors
    erfolgreich getestet mit SDK Version 3.4.2 und nRF9151 DK Board 7.12.2026 Tim Schäfer

    wichtige Header-Dateien:
    zephyr/kernel.h
    zephyr/logging/log.h
    zephyr/devicetree.h
    zephyr/drivers/i2c.h
    hall.h
    und Standard C Librarys

    wichtige prj.conf Einstellungen:
    CONFIG_LOG=y
    CONFIG_LOG_MODE_IMMEDIATE=n
    CONFIG_LOG_DEFAULT_LEVEL=3
    CONFIG_CBPRINTF_FP_SUPPORT=y
    CONFIG_I2C=y

    Beim Hall-Effekt-Sensor handelt es sich um einen I2C Sensor. Dieser benötigt neben VCC und GND zwei weitere Leitungen.
    SDA (Serial Data) und SCL (Serial Clock). Über diese beiden Leitungen läudt der I2C Bus und die komplette Datenkommunikation des Sensors.
    Der Bus funktioniert im Master-Slave Prinzip.
    Der Slave wartet solange bis der Master ihm sagt was er machen soll.

    Der Sensor wird in der hall_init() funktion initialisiert. Dies geschieht auch über den I2C Bus.
    hierfür wurden die wichtigsten Register im Code hinterlegt. Außerdem wurden für jedes Register das optimale Bitmuster zum konfigurieren hinterlegt.

    Der Interrupt Pin des Sensors wird nicht benötigt.

    Zum schreiben der Register wurde eine Hilfsfunktion angelegt. Da der TMAG nach dem Aufwachen kein Acknowledge Bit sendet. Weswegen pro Schreibvorgang mehrere Durchläufe möglich sein können.

    Um die Daten aus den Registern zurückzulesen wird ein burst_read benutzt.
    Dieser Befehl benötigt die Adresse des ersten zulesenen Registers und die Anzahl an Registern die gelesen werden soll.
    Sobald ein Register ausgelesen wurde inkrementiert sich das register automatisch und der Befehl liest weiter.

    Um die ganzen Daten auszugeben wurden die roh Daten laut Datenblatt umgerechnet.

    Um später festzustellen ob das Gerät an einer metallischen Oberfläche magnetisch befestigt wurde muss eventuell noch die b_baseline und das b_delta angepasst werden.
    Dies ist leider erst im fertigen Gehäuse möglich.

    Wenn der Sensor gerade nicht Daten liefert schläft dieser dauerhaft. Laut Datenblatt benötigt der Sensor im SleepMode nur 5nA dies lässt sich leider zurzeit nicht feststellen da das Equipment nicht dafür ausgelegt ist.
    Vor jeder Messung wurd der Sensor aufgeweckt um zu messen. die Daten werden erst abgefragt wenn im CONV_STATUS Register das passende Bit (IS_READY) gesetzt wurde.

*/

#pragma once

enum hall_axis
{
    HALL_AXIS_X,
    HALL_AXIS_Y,
    HALL_AXIS_Z
};

struct hall_data
{
    double b_total; // Magnetfeld gesamt geometrisch addiert
    double temp;    // Temperatur des Sensors
    char attached;  // ja oder nein
};

int hall_init();

int hall_int_init();

int hall_int_enable(bool enable);

int hall_set_threshold(enum hall_axis axis, int8_t threshold_mt, bool trigger_below);

int hall_read(struct hall_data *data);