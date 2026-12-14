// Siehe Dokumentation in hall.h

#include "main.h"
#include "hall.h"

LOG_MODULE_REGISTER(hall, LOG_LEVEL_INF); // Logging für Seriellen Monitor

#define TMAG5273_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(ti_tmag5273)
static const struct i2c_dt_spec hall_i2c = I2C_DT_SPEC_GET(TMAG5273_NODE);	// Erzeugt eine Struktur zum Konfigurieren des Sensors

// Hier später anpassen um Magnetfeldsensor zu Kalibrieren
#define b_baseline 1.0 // Da Magnete im Gehäuse sind wird der Sensor immer was ausgeben das wird hier eingestellt
#define b_delta 1.0    // Sobald das Gehäuse magnetisch irgendwo haftet ändert sich das Magnetfeld total-baseline hier wird das delta dafür eingestellt

// Register adressen
#define DEVICE_CONFIG_1 0x00 // Bit: 7 CRC, 6-5 Temperatur Kompensation, 4-2 Averaging, 1-0 I2C mode
#define DEVICE_CONFIG_2 0x01 // Bit: 7-5 Interrupt Hyterese, 4 Low Power, 3 i2c Glitch-Filter, 2 Trigger Mode, 1-0 Operating Mode
#define SENSOR_CONFIG_1 0x02 // Bit: 7-4 Magnet Channel aktivieren, 3-0 Sleeptime wichtig für wake and sleep mode
#define SENSOR_CONFIG_2 0x03 // Bit: 7 Reserved, 6 Interrupt Threshold, 5 Interrupt richtung, 4 Gain adjustment, 3-2 Angle calc, 1 magnetic range x,y, 0 magnetic range z
#define T_CONFIG 0x07        // Bit: 7-1 Temp Threshold, 0 Temp enable
#define INT_CONFIG_1 0x08    // Bit: 7-2 verschiedene Interrupt einstellungen, 1 Reserved, 0 Interrupt Pin enable
#define T_MSB_RESULT 0x10    // Temperatur Daten MSB alle weiteren Daten folgen bis einschl. 0x17
#define CONV_STATUS 0x18     // Zur Abfrage ob fertig gemessen wurde und für Fehler Bit 0 0h nicht bereit zum lesen, 1h bereit zum lesen

// Konfigurations-Werte für Register
#define D_CONF_1 0b00010100   // 32x Averaging
#define D_CONF_2_1 0b00000001 // Low-Power und Sleep-Mode
#define D_CONF_2_2 0b00000010 // Low-Power und trigger measure
#define S_CONF_1 0b01110000   // Channel X,Y,Z aktivieren
#define S_CONF_2 0b00000000   // +-40mT (default wert)
#define T_CONF 0b00000001     // Temperatur Channel aktivieren
#define I_CONF_1 0b00000001   // INT Pin disable
#define IS_READY 0b00000001   // Bitmuster für Messungen fertig

// Temperaturumrechnung
#define T_SENS_T0 25.0	// T0
#define T_ADC_T0 17508.0	// ADC bei T0
#define T_ADC_RES 58.0	// Auflösung

// Magnetfeldumrechnung
#define MAGNET_SENSITIVITY 820.0	// Datenblattwert


// Hilfsfunktion da das Acknowledgment Bit nach dem Aufwchen des Sensors nicht gesendet wird.
// Deswegen mehrfacher Versuch Daten zu schreiben um Fehler zu verhindern
static int tmag_write_reg(uint8_t reg, uint8_t val)
{
    int ret;
    for (int i = 0; i < 3; i++)
    {
        ret = i2c_reg_write_byte_dt(&hall_i2c, reg, val);
        if (ret == 0)
        {
            return 0; // Schreibvorgang erfolgreich
        }
        // Nach dem 1. NACK wacht der Sensor aus dem Sleep auf (braucht ~50 us)
        k_usleep(100);
    }
    return ret;
}

int hall_init()
{
    if (!i2c_is_ready_dt(&hall_i2c))
    {
        LOG_ERR("Sensor nicht bereit!");
        return -ENODEV;
    }

    int ret;

    ret = tmag_write_reg(DEVICE_CONFIG_1, D_CONF_1);
    if (ret != 0)
    {
        LOG_ERR("1. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = tmag_write_reg(SENSOR_CONFIG_1, S_CONF_1);
    if (ret != 0)
    {
        LOG_ERR("2. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = tmag_write_reg(SENSOR_CONFIG_2, S_CONF_2);
    if (ret != 0)
    {
        LOG_ERR("3. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = tmag_write_reg(T_CONFIG, T_CONF);
    if (ret != 0)
    {
        LOG_ERR("4. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = tmag_write_reg(INT_CONFIG_1, I_CONF_1);
    if (ret != 0)
    {
        LOG_ERR("5. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_1);
    if (ret != 0)
    {
        LOG_ERR("6. Register konnte nicht beschrieben werden");
        return ret;
    }

    LOG_INF("Hall-Sensor initialisiert");

    return 0;
}

int hall_read(struct hall_data *data)
{
    if (data == NULL)
    {
        return -EINVAL;
    }

    int ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_2);
    if (ret != 0)
    {
        LOG_ERR("Fehler beim Triggern der Messung: %d", ret);
        return ret;
    }

    int timeout = 20;
    uint8_t status = 0;
    do
    {
        k_msleep(1); // 1ms warten um Bus nicht zu überlasten
        i2c_reg_read_byte_dt(&hall_i2c, CONV_STATUS, &status);
        timeout--;
    } while (timeout > 0 && !(status & IS_READY)); // Checkt ob Daten bereit zum auslesen sind

    if (timeout == 0)
    {
        LOG_ERR("TMAG Timeout beim lesen");
        return -ETIMEDOUT;
    }

    uint8_t buffer[8];

    ret = i2c_burst_read_dt(&hall_i2c, T_MSB_RESULT, buffer, 8);
    if (ret != 0)
    {
        LOG_ERR("I2C Burst-Read fehlgeschlagen: %d", ret);
        return ret;
    }

    int16_t raw_temp = (int16_t)((buffer[0] << 8) | buffer[1]);
    int16_t raw_x = (int16_t)((buffer[2] << 8) | buffer[3]);
    int16_t raw_y = (int16_t)((buffer[4] << 8) | buffer[5]);
    int16_t raw_z = (int16_t)((buffer[6] << 8) | buffer[7]);

    double b_x = (double)raw_x / MAGNET_SENSITIVITY;
    double b_y = (double)raw_y / MAGNET_SENSITIVITY;
    double b_z = (double)raw_z / MAGNET_SENSITIVITY;

    data->b_total = sqrt(b_x * b_x +
                         b_y * b_y +
                         b_z * b_z);

    data->temp = T_SENS_T0 + ((double)(raw_temp - T_ADC_T0) / T_ADC_RES); // Temperatur in °C laut datenblatt

    double b_delta_temp = fabs(data->b_total - b_baseline);
    if (b_delta_temp >= b_delta)
    {
        data->attached = 'y';
    }
    else
    {
        data->attached = 'n';
    }

    LOG_INF("Daten stehen bereit");

    tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_1);

    return 0;
}
