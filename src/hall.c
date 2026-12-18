// Siehe Dokumentation in hall.h

#include "main.h"
#include "hall.h"

LOG_MODULE_REGISTER(hall, LOG_LEVEL_INF); // Logging für Seriellen Monitor

#define TMAG5273_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(ti_tmag5273)
static const struct i2c_dt_spec hall_i2c = I2C_DT_SPEC_GET(TMAG5273_NODE); // Erzeugt eine Struktur zum Konfigurieren des Sensors
// GPIO fuer den INT-Pin des TMAG5273 (muss in app.overlay unter tmag5273_sensor als irq-gpios definiert sein)
static const struct gpio_dt_spec hall_int_pin = GPIO_DT_SPEC_GET(DT_NODELABEL(tmag5273_sensor), int_gpios);
static struct gpio_callback hall_cb_data;

// Hier später anpassen um Magnetfeldsensor zu Kalibrieren
#define b_baseline 1.0 // Da Magnete im Gehäuse sind wird der Sensor immer was ausgeben das wird hier eingestellt
#define b_delta 1.0    // Sobald das Gehäuse magnetisch irgendwo haftet ändert sich das Magnetfeld total-baseline hier wird das delta dafür eingestellt

// Register adressen
#define DEVICE_CONFIG_1 0x00 // Bit: 7 CRC, 6-5 Temp-Komp, 4-2 Averaging, 1-0 I2C mode
#define DEVICE_CONFIG_2 0x01 // Bit: 7-5 THR_HYST, 4 Low Power, 3 Glitch-Filter, 2 Trigger, 1-0 Operating Mode
#define SENSOR_CONFIG_1 0x02 // Bit: 7-4 MAG_CH_EN, 3-0 SLEEPTIME (W&S Intervall)
#define SENSOR_CONFIG_2 0x03 // Bit: 6 THRX_COUNT, 5 MAG_THR_DIR, 3-2 ANGLE_EN, 1 X_Y_RANGE, 0 Z_RANGE
#define X_THR_CONFIG 0x04    // Schwellwert X-Achse (8-Bit Zweierkomplement, 0x00 = Vergleich aus)
#define Y_THR_CONFIG 0x05    // Schwellwert Y-Achse (8-Bit Zweierkomplement, 0x00 = Vergleich aus)
#define Z_THR_CONFIG 0x06    // Schwellwert Z-Achse (8-Bit Zweierkomplement, 0x00 = Vergleich aus)
#define T_CONFIG 0x07        // Bit: 7-1 Temp Threshold, 0 Temp enable
#define INT_CONFIG_1 0x08    // Bit: 7 RSLT_INT, 6 THRSLD_INT, 5 INT_STATE, 4-2 INT_MODE, 0 MASK_INTB
#define T_MSB_RESULT 0x10    // Temperatur Daten MSB bis 0x17 (Z LSB)
#define CONV_STATUS 0x18     // Bit 0: RESULT_STATUS (1 = bereit zum Lesen)

// Konfigurations-Werte für Register
#define D_CONF_1 0b00010100         // 32x Averaging
#define D_CONF_2_STANDBY 0b00000000 // THR_HYST=000b, Low-Power, Standby-Mode (00b)
#define D_CONF_2_SLEEP 0b00000001   // THR_HYST=000b, Low-Power, Sleep-Mode (01b)
#define D_CONF_2_TRIG 0b00000010    // THR_HYST=000b, Low-Power, Trigger/Continuous (10b)
#define D_CONF_2_WS 0b00000011      // THR_HYST=000b, Low-Power, Wake-up & Sleep Mode (11b)
#define S_CONF_1 0b01111001         // MAG_CH_EN=0111b (X,Y,Z), SLEEPTIME=1001b (1000ms)
#define S_CONF_2_BASE 0b00000000    // Basiswert SENSOR_CONFIG_2: THRX_COUNT=0 (1 Crossing), +-40mT; Bit 5 (MAG_THR_DIR) wird dynamisch gesetzt
#define MAG_THR_DIR_BIT BIT(5)      // 1 = Feld unter Schwellwert, 0 = Feld ueber Schwellwert
#define T_CONF 0b00000001           // Temperatur Channel aktivieren
#define I_CONF_1_EN 0b01100100      // 0x64: Threshold-Interrupt als 10us Puls auf INT-Pin
#define I_CONF_1_DIS 0b00000001     // 0x01: INT-Pin deaktiviert
#define IS_READY 0b00000001         // Bitmuster fuer Messung fertig

// Standard-Schwellwert fuer Z-Achse (TMAG parallel zur Haftflaeche -> Z zeigt vom Untergrund weg)
// Bei +-40mT (TMAG5273A1) gilt: 1 LSB = 40 / 128 = 0,3125 mT
// Wert im fertigen Gehaeuse mit hall_read() ausmessen und anpassen!
#define DEFAULT_THR_AXIS HALL_AXIS_Z
#define DEFAULT_THR_MT 5
#define DEFAULT_THR_BELOW true

// Temperaturumrechnung
#define T_SENS_T0 25.0   // T0
#define T_ADC_T0 17508.0 // ADC bei T0
#define T_ADC_RES 58.0   // Auflösung

// Magnetfeldumrechnung
#define MAGNET_SENSITIVITY 820.0 // Datenblattwert

static bool hall_int_active = false;

// Hilfsfunktion: Mehrfacher Schreibversuch, da TMAG beim Aufwachen aus Sleep/W&S das erste ACK auslassen kann
static int tmag_write_reg(uint8_t reg, uint8_t val)
{
    int ret = -EIO;
    for (int i = 0; i < 5; i++)
    {
        ret = i2c_reg_write_byte_dt(&hall_i2c, reg, val);
        if (ret == 0)
        {
            return 0;
        }
        k_usleep(500);
    }
    return ret;
}

// Interrupt-Service-Routine bei Magnetfeld-Schwellwertueber-/-unterschreitung (Geraet abgeloest)
static void hall_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(cb);
    ARG_UNUSED(pins);

    LOG_WRN("Magnetische Haftung verloren! Hall-Interrupt ausgeloest.");
    main_set_wakeup_reason(threshold);
    trigger_system_wakeup();
}

int hall_int_init(void)
{
    int ret;

    if (!gpio_is_ready_dt(&hall_int_pin))
    {
        LOG_ERR("Hall INT-GPIO nicht bereit!");
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&hall_int_pin, GPIO_INPUT);
    if (ret < 0)
    {
        LOG_ERR("Fehler beim Konfigurieren des Hall INT-GPIO (%d)", ret);
        return ret;
    }

    /* TMAG5273 INT-Pin ist Active-Low (bei GPIO_ACTIVE_LOW im Overlay ist TO_ACTIVE = fallende Flanke) */
    ret = gpio_pin_interrupt_configure_dt(&hall_int_pin, GPIO_INT_EDGE_TO_ACTIVE);
    if (ret < 0)
    {
        LOG_ERR("Fehler beim Aktivieren des Hall GPIO-Interrupts (%d)", ret);
        return ret;
    }

    gpio_init_callback(&hall_cb_data, hall_isr, BIT(hall_int_pin.pin));
    ret = gpio_add_callback(hall_int_pin.port, &hall_cb_data);
    if (ret < 0)
    {
        LOG_ERR("Fehler beim Registrieren des Hall Callbacks (%d)", ret);
        return ret;
    }

    LOG_INF("Hall-Interrupt initialisiert (Pin %d).", hall_int_pin.pin);
    return 0;
}

int hall_set_threshold(enum hall_axis axis, int8_t threshold_mt, bool trigger_below)
{
    if (!i2c_is_ready_dt(&hall_i2c))
    {
        return -ENODEV;
    }

    if (threshold_mt > 39)
    {
        threshold_mt = 39;
    }
    else if (threshold_mt < -39)
    {
        threshold_mt = -39;
    }

    // Umrechnung mT -> 8-Bit Zweierkomplement (1 LSB = 40/128 = 0,3125 mT)
    int16_t raw_code = ((int16_t)threshold_mt * 128) / 40;
    if (raw_code > 127)
    {
        raw_code = 127;
    }
    else if (raw_code < -128)
    {
        raw_code = -128;
    }
    uint8_t code = (uint8_t)((int8_t)raw_code);

    // 1. Richtung in SENSOR_CONFIG_2 setzen (MAG_THR_DIR)
    uint8_t s_conf2 = S_CONF_2_BASE;
    if (trigger_below)
    {
        s_conf2 |= MAG_THR_DIR_BIT; // 1 = Interrupt wenn Feld unter Schwelle
    }

    int ret = tmag_write_reg(SENSOR_CONFIG_2, s_conf2);
    if (ret != 0)
    {
        return ret;
    }

    // 2. Nur die gewaehlte Achse aktivieren; andere Achsen mit 0x00 deaktivieren
    uint8_t x_val = (axis == HALL_AXIS_X) ? code : 0x00;
    uint8_t y_val = (axis == HALL_AXIS_Y) ? code : 0x00;
    uint8_t z_val = (axis == HALL_AXIS_Z) ? code : 0x00;

    ret = tmag_write_reg(X_THR_CONFIG, x_val);
    if (ret != 0)
        return ret;

    ret = tmag_write_reg(Y_THR_CONFIG, y_val);
    if (ret != 0)
        return ret;

    ret = tmag_write_reg(Z_THR_CONFIG, z_val);
    if (ret != 0)
        return ret;

    const char *axis_name = (axis == HALL_AXIS_X) ? "X" : (axis == HALL_AXIS_Y) ? "Y"
                                                                                : "Z";
    LOG_INF("Hall-Schwellwert: Achse=%s, %d mT (Code=0x%02x), Richtung=%s",
            axis_name, threshold_mt, code,
            trigger_below ? "UNTER Schwelle" : "UEBER Schwelle");

    return 0;
}

int hall_int_enable(bool enable)
{
    int ret;

    if (!i2c_is_ready_dt(&hall_i2c))
    {
        return -ENODEV;
    }

    if (enable)
    {
        ret = tmag_write_reg(INT_CONFIG_1, I_CONF_1_EN);
        if (ret != 0)
            return ret;

        ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_WS);
        if (ret != 0)
            return ret;

        if (gpio_is_ready_dt(&hall_int_pin))
        {
            ret = gpio_pin_interrupt_configure_dt(&hall_int_pin, GPIO_INT_EDGE_TO_ACTIVE);
            if (ret < 0)
                return ret;
        }

        hall_int_active = true;
        LOG_INF("Hall-Ueberwachung (Wake-up & Sleep Interrupt) aktiviert.");
    }
    else
    {
        if (gpio_is_ready_dt(&hall_int_pin))
        {
            ret = gpio_pin_interrupt_configure_dt(&hall_int_pin, GPIO_INT_DISABLE);
            if (ret < 0)
                return ret;
        }

        ret = tmag_write_reg(INT_CONFIG_1, I_CONF_1_DIS);
        if (ret != 0)
            return ret;

        ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_SLEEP);
        if (ret != 0)
            return ret;

        hall_int_active = false;
        LOG_INF("Hall-Ueberwachung deaktiviert (Sleep-Mode).");
    }

    return 0;
}

int hall_init(void)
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

    ret = tmag_write_reg(T_CONFIG, T_CONF);
    if (ret != 0)
    {
        LOG_ERR("4. Register konnte nicht beschrieben werden");
        return ret;
    }

    // Setzt auch SENSOR_CONFIG_2 (MAG_THR_DIR) und aktiviert nur die Z-Achse
    ret = hall_set_threshold(DEFAULT_THR_AXIS, DEFAULT_THR_MT, DEFAULT_THR_BELOW);
    if (ret != 0)
    {
        LOG_ERR("Schwellwert konnte nicht gesetzt werden");
        return ret;
    }

    // Standardmaessig INT-Pin erst mal aus und Sleep-Mode; Aktivierung ueber hall_int_enable(true)
    ret = tmag_write_reg(INT_CONFIG_1, I_CONF_1_DIS);
    if (ret != 0)
    {
        LOG_ERR("5. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_SLEEP);
    if (ret != 0)
    {
        LOG_ERR("6. Register konnte nicht beschrieben werden");
        return ret;
    }

    hall_int_active = false;
    LOG_INF("Hall-Sensor initialisiert.");

    return 0;
}

int hall_read(struct hall_data *data)
{
    if (data == NULL)
    {
        LOG_ERR("hall_read: Ungueltiger Zeiger (data == NULL)!");
        return -EINVAL;
    }

    if (!i2c_is_ready_dt(&hall_i2c))
    {
        LOG_ERR("hall_read: I2C-Bus fuer TMAG5273 ist nicht bereit!");
        return -ENODEV;
    }

    /* 1. Sensor aus Sleep / W&S sicher in Standby (00b) wecken, damit Registerzugriff aktiv ist */
    int ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_STANDBY);
    if (ret != 0)
    {
        LOG_ERR("hall_read: Aufwecken in Standby-Mode fehlgeschlagen (ret=%d)!", ret);
        return ret;
    }
    k_msleep(5); /* Tstart_sleep sicher abwarten */

    /* 2. Messung im Continuous Mode (10b) starten */
    ret = tmag_write_reg(DEVICE_CONFIG_2, D_CONF_2_TRIG);
    if (ret != 0)
    {
        LOG_ERR("hall_read: Starten der Messung (Continuous Mode) fehlgeschlagen (ret=%d)!", ret);
        int sleep_ret = tmag_write_reg(DEVICE_CONFIG_2, hall_int_active ? D_CONF_2_WS : D_CONF_2_SLEEP);
        if (sleep_ret != 0)
        {
            LOG_ERR("hall_read: Ruecksetzen in Sleep/W&S nach Trigger-Fehler fehlgeschlagen (ret=%d)!", sleep_ret);
        }
        return ret;
    }

    /* 3. Auf RESULT_STATUS (Bit 0) warten (bei 32x Avg + Temp bis zu 50 ms Puffer) */
    int timeout = 50;
    uint8_t status = 0;
    do
    {
        k_msleep(1);
        ret = i2c_reg_read_byte_dt(&hall_i2c, CONV_STATUS, &status);
        if (ret != 0)
        {
            LOG_WRN("hall_read: I2C-Fehler beim Lesen von CONV_STATUS (ret=%d, Rest-Timeout=%d)", ret, timeout);
        }
        timeout--;
    } while (timeout > 0 && (ret != 0 || !(status & IS_READY)));

    if (timeout == 0)
    {
        uint8_t dc1 = 0, dc2 = 0, sc1 = 0, tc = 0, dev_status = 0;
        int r1 = i2c_reg_read_byte_dt(&hall_i2c, DEVICE_CONFIG_1, &dc1);
        int r2 = i2c_reg_read_byte_dt(&hall_i2c, DEVICE_CONFIG_2, &dc2);
        int r3 = i2c_reg_read_byte_dt(&hall_i2c, SENSOR_CONFIG_1, &sc1);
        int r4 = i2c_reg_read_byte_dt(&hall_i2c, T_CONFIG, &tc);
        int r5 = i2c_reg_read_byte_dt(&hall_i2c, 0x1C, &dev_status); /* DEVICE_STATUS */

        LOG_ERR("hall_read: TMAG Timeout! CONV_STATUS=0x%02x (last_ret=%d) | DEV_STATUS=0x%02x (r5=%d)",
                status, ret, dev_status, r5);
        LOG_ERR("hall_read: Register-Dump: DC1=0x%02x(%d) DC2=0x%02x(%d) SC1=0x%02x(%d) TC=0x%02x(%d)",
                dc1, r1, dc2, r2, sc1, r3, tc, r4);

        uint8_t dbg_buf[8] = {0};
        int r_dbg = i2c_burst_read_dt(&hall_i2c, T_MSB_RESULT, dbg_buf, sizeof(dbg_buf));
        LOG_ERR("hall_read: Rohdaten trotz Timeout (r=%d): T=%02x%02x X=%02x%02x Y=%02x%02x Z=%02x%02x",
                r_dbg, dbg_buf[0], dbg_buf[1], dbg_buf[2], dbg_buf[3],
                dbg_buf[4], dbg_buf[5], dbg_buf[6], dbg_buf[7]);

        int sleep_ret = tmag_write_reg(DEVICE_CONFIG_2, hall_int_active ? D_CONF_2_WS : D_CONF_2_SLEEP);
        if (sleep_ret != 0)
        {
            LOG_ERR("hall_read: Ruecksetzen in Sleep/W&S nach Timeout fehlgeschlagen (ret=%d)!", sleep_ret);
        }
        return -ETIMEDOUT;
    }

    /* 4. Temperatur + X/Y/Z (8 Bytes ab T_MSB_RESULT) per Burst-Read auslesen */
    uint8_t buffer[8];
    ret = i2c_burst_read_dt(&hall_i2c, T_MSB_RESULT, buffer, sizeof(buffer));
    if (ret != 0)
    {
        LOG_ERR("hall_read: I2C Burst-Read der Ergebnisregister fehlgeschlagen (ret=%d)!", ret);
        int sleep_ret = tmag_write_reg(DEVICE_CONFIG_2, hall_int_active ? D_CONF_2_WS : D_CONF_2_SLEEP);
        if (sleep_ret != 0)
        {
            LOG_ERR("hall_read: Ruecksetzen in Sleep/W&S nach Burst-Read-Fehler fehlgeschlagen (ret=%d)!", sleep_ret);
        }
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

    data->temp = T_SENS_T0 + ((double)(raw_temp - T_ADC_T0) / T_ADC_RES);

    LOG_INF("Hall-Achsen: X=%.2f mT, Y=%.2f mT, Z=%.2f mT (Total=%.2f mT), Temp=%.2f C",
            b_x, b_y, b_z, data->b_total, data->temp);

    double b_delta_temp = fabs(data->b_total - b_baseline);
    if (b_delta_temp >= b_delta)
    {
        data->attached = 'y';
    }
    else
    {
        data->attached = 'n';
    }

    /* 5. Nach dem Auslesen wieder in den vorherigen Modus zurueckkehren */
    uint8_t target_mode = hall_int_active ? D_CONF_2_WS : D_CONF_2_SLEEP;
    ret = tmag_write_reg(DEVICE_CONFIG_2, target_mode);
    if (ret != 0)
    {
        LOG_ERR("hall_read: Fehler beim Zurueckschalten in %s-Mode (ret=%d)!",
                hall_int_active ? "W&S" : "Sleep", ret);
        return ret;
    }

    return 0;
}