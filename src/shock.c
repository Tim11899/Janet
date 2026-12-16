// Siehe Dokumentation in shock.h

#include "main.h"
#include "shock.h"

#ifndef PI
#define PI 3.1415926535
#endif

LOG_MODULE_REGISTER(accel, LOG_LEVEL_INF); // Logging für Seriellen Monitor

#define LSM6DSO_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(st_lsm6dso)
static const struct i2c_dt_spec accel_i2c = I2C_DT_SPEC_GET(LSM6DSO_NODE); // Erzeugt eine Struktur zum Konfigurieren des Sensors

static const struct gpio_dt_spec accel_int1 = GPIO_DT_SPEC_GET(DT_NODELABEL(lsm6dso_sensor), irq_gpios); // Erzeugt eine extra Struktur nur für den Interrupt
static struct gpio_callback accel_cb_data;

// Register Adressen Konfiguration (schreiben)
#define CTRL1_XL 0x10    // Bit: 7-4 Output Data Rate, 3-2 Messbereich, 1 2.Filterstufe, 0 reserved
#define CTRL2_G 0x11     // Gyroskop. wird deaktiviert um energie zu sparen
#define CTRL3_G 0x12     // Bit: 6 Register aktualisieren beim lesen, 2 Auto inkrement beim burst lesen
#define CTRL5_C 0x14     // Bit: 7 Ultra Low Power
#define TAP_CFG2 0x58    // Bit: 7 Interrupt enable, 6-5 sleep mode
#define WAKE_UP_DUR 0x5c // Bit: 7 FreeFall Dauer Bit 5, 3-0 Wann sleepmode aktiv wird 1LSB = 512/ODR
#define FREE_FALL 0x5d   // FreeFall Duration Bit: 7-3 Sturzdauer 1LSB = 1/ODR, 2-0 Schwellwert Sturz ca. 18 cm
#define MD1_CFG 0x5e     // FreeFall auf INT1 legen

// Registerwerte zur Konfiguration
#define CTRL1 0b00110000 // 52Hz, +- 2g
#define CTRL2 0b00000000 // ausschalten
#define CTRL3 0b01000100 // Register nicht aktualisieren, auto inkrement an
#define CTRL5 0b10000000 // Ultra Low Power einschalten
#define CFG2 0b10100000  // Interrupt enabled, Sleep Mode aktiv
#define SLEEP 0b00000001 // nach ~10 sek in den sleepmode
#define FALL 0b1010011   // ca. 18cm Fallhöhe und 312 * e-3 * 9,81m/s^2
#define CFG 0b00010000   // Freefall auf INT1 routen

// Register Adressen Daten (lesen)
#define ALL_INT_SRC 0x1a
#define WAKE_UP_SRC 0x1b
#define STATUS_REG 0x1e
#define OUT_TEMP_L 0x20 // H bei 0x21
#define OUTX_L_A 0x28   // und darauffolgende bis einschl. 0x2d
#define IS_READY 0b0000101

// Temperatur umrechnung
#define T0 25.0
#define T_SENS 256.0

// Winkel berechnung
#define rad2grad (180.0 / PI)

// Interrupt-Service-Routine welche automatisch ausgeführt wird
static void shock_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
    LOG_WRN("Freierfall erkannt! Interrupt ausgelöst");
    main_set_wakeup_reason(threshold); // Setze den Aufwachgrund auf "threshold"
    trigger_system_wakeup();
}

// Initialisiern des Interrupts
int shock_int_init()
{
    int ret;
    if (!gpio_is_ready_dt(&accel_int1)) // Treiber geladen?
    {
        return -ENODEV;
    }

    ret = gpio_pin_configure_dt(&accel_int1, GPIO_INPUT); // Pin als Input konfigurieren
    if (ret < 0)
    {
        return ret;
    }

    ret = gpio_pin_interrupt_configure_dt(&accel_int1, GPIO_INT_EDGE_TO_ACTIVE); // Auf welche flanke geachtet werden soll
    if (ret < 0)
    {
        return ret;
    }

    gpio_init_callback(&accel_cb_data, shock_isr, BIT(accel_int1.pin)); // Welche Fubktion beim Interrupt ausgelöst werden soll
    ret = gpio_add_callback(accel_int1.port, &accel_cb_data);

    LOG_INF("Interrupt initialisiert");

    return ret;
}

int shock_init()
{
    if (!i2c_is_ready_dt(&accel_i2c))
    {
        LOG_ERR("LSM6DSOX-Sensor ist nicht bereit!");
        return -ENODEV; // Fehlercode zurückgeben
    }
    int ret;

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL1_XL, CTRL1);
    if (ret != 0)
    {
        LOG_ERR("1. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL2_G, CTRL2);
    if (ret != 0)
    {
        LOG_ERR("2. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL3_G, CTRL3);
    if (ret != 0)
    {
        LOG_ERR("3. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL5_C, CTRL5);
    if (ret != 0)
    {
        LOG_ERR("4. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, TAP_CFG2, CFG2);
    if (ret != 0)
    {
        LOG_ERR("5. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, WAKE_UP_DUR, SLEEP);
    if (ret != 0)
    {
        LOG_ERR("6. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, FREE_FALL, FALL);
    if (ret != 0)
    {
        LOG_ERR("7. Register konnte nicht beschrieben werden");
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, MD1_CFG, CFG);
    if (ret != 0)
    {
        LOG_ERR("8. Register konnte nicht beschrieben werden");
        return ret;
    }

    LOG_INF("LSM6DSOX-Sensor initialisiert.");

    return ret;
}

int shock_read(struct shock_data *data)
{
    if (data == NULL)
    {
        return -EINVAL;
    }

    int ret;
    int timeout = 20;
    uint8_t status = 0;
    do
    {
        k_msleep(1); // 1ms warten um Bus nicht zu überlasten
        i2c_reg_read_byte_dt(&accel_i2c, STATUS_REG, &status);
        timeout--;
    } while (timeout > 0 && !(status & IS_READY)); // Checkt ob Daten bereit zum auslesen sind

    if (timeout == 0)
    {
        LOG_ERR("ACCEL Timeout beim lesen");
        return -ETIMEDOUT;
    }

    uint8_t buffer[6];
    ret = i2c_burst_read_dt(&accel_i2c, OUT_TEMP_L, buffer, 2);
    if (ret != 0)
    {
        LOG_ERR("I2C Burst-Read fehlgeschlagen: %d", ret);
        return ret;
    }

    int16_t raw_temp = (int16_t)((buffer[1] << 8) | buffer[0]);
    data->temp = T0 + raw_temp / T_SENS;

    ret = i2c_burst_read_dt(&accel_i2c, OUTX_L_A, buffer, 6);
    if (ret != 0)
    {
        LOG_ERR("I2C Burst-Read fehlgeschlagen: %d", ret);
        return ret;
    }
    int16_t raw_x = (int16_t)((buffer[1] << 8) | buffer[0]);
    int16_t raw_y = (int16_t)((buffer[3] << 8) | buffer[2]);
    int16_t raw_z = (int16_t)((buffer[5] << 8) | buffer[4]);

    data->pitch = atan2(raw_x, sqrt(raw_y * raw_y + raw_z * raw_z)) * rad2grad;
    data->roll = atan2(raw_y, sqrt(raw_x * raw_x + raw_z * raw_z)) * rad2grad;

    LOG_INF("Daten bereit");

    return 0;
}