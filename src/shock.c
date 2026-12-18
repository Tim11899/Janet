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
#define CTRL3_C 0x12     // Bit: 6 Register aktualisieren beim lesen, 2 Auto inkrement beim burst lesen
#define CTRL5_C 0x14     // Bit: 7 Ultra Low Power
#define TAP_CFG0 0x56    // Bit: 4 SLOPE_FDS (0 = Slope-Filter für Wake-Up)
#define TAP_CFG2 0x58    // Bit: 7 Interrupt enable, 6-5 sleep mode
#define WAKE_UP_THS 0x5b // Bit: 5-0 WK_THS[5:0] (1 LSB = FS_XL / 64 = 31,25 mg bei +-2g)
#define WAKE_UP_DUR 0x5c // Bit: 7 FreeFall Daür Bit 5, 3-0 Wann sleepmode aktiv wird 1LSB = 512/ODR
#define MD1_CFG 0x5e     // FreeFall auf INT1 legen

// Registerwerte zur Konfiguration
#define CTRL1 0b00110000       // 52 Hz, +-2 g
#define CTRL1_OFF 0b00000000   // Power-Down (ODR = 0)
#define CTRL2 0b00000000       // Gyroskop ausschalten
#define CTRL3 0b01000100       // BDU aktiv, Auto-Inkrement an
#define CTRL5 0b10000000       // Ultra Low Power einschalten
#define CFG0_SLOPE 0b00000000  // Slope-Filter für Wake-Up aktiv (filtert 1g Erdbeschleunigung raus)
#define CFG2 0b10100000        // Interrupts enabled, Inactivity-Sleep (12,5 Hz) aktiv
#define CFG2_NO_INT 0b00100000 // Interrupts disabled, Inactivity-Sleep aktiv
#define WU_DUR 0b00000001      // WAKE_DUR=0 (sofort bei 1 Spike), WAKE_THS_W=0 (FS/64), SLEEP_DUR=1 (~10s)
#define MD1_WU 0b00100000      // INT1_WU (Wake-Up / Erschütterung) auf INT1 routen
#define MD1_OFF 0b00000000     // Kein Routing auf INT1

// Empfindlichkeitsstufen für WAKE_UP_THS (0x5B) bei FS = +-2 g (1 LSB = 31,25 mg Delta)
#define WU_SENS_LOW 0b00110000  // Level 1 (unempfindlich): ~1,50 g Delta (nur harter Aufprall) 48
#define WU_SENS_MED 0b00011000  // Level 2 (mittel):        ~0,75 g Delta (Sturz/Landung) 24
#define WU_SENS_HIGH 0b00001010 // Level 3 (empfindlich):   ~0,31 g Delta (leichter Stoss) 10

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
    LOG_WRN("Interrupt ausgelöst");
    main_set_wakeup_reason(threshold); // Setze den Aufwachgrund auf "threshold" muss evtl noch angepasst werden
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

    LOG_DBG("Interrupt initialisiert");

    return ret;
}

int shock_init()
{
    if (!i2c_is_ready_dt(&accel_i2c))
    {
        LOG_ERR("LSM6DSOX-Sensor ist nicht bereit!");
        return -ENODEV;
    }
    int ret;

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL1_XL, CTRL1);
    if (ret != 0)
    {
        LOG_ERR("CTRL1_XL konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL2_G, CTRL2);
    if (ret != 0)
    {
        LOG_ERR("CTRL2_G konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL3_C, CTRL3);
    if (ret != 0)
    {
        LOG_ERR("CTRL3_C konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL5_C, CTRL5);
    if (ret != 0)
    {
        LOG_ERR("CTRL5_C konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, TAP_CFG0, CFG0_SLOPE);
    if (ret != 0)
    {
        LOG_ERR("TAP_CFG0 konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, WAKE_UP_DUR, WU_DUR);
    if (ret != 0)
    {
        LOG_ERR("WAKE_UP_DUR konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, WAKE_UP_THS, WU_SENS_MED);
    if (ret != 0)
    {
        LOG_ERR("WAKE_UP_THS konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, TAP_CFG2, CFG2);
    if (ret != 0)
    {
        LOG_ERR("TAP_CFG2 konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    ret = i2c_reg_write_byte_dt(&accel_i2c, MD1_CFG, MD1_WU);
    if (ret != 0)
    {
        LOG_ERR("MD1_CFG konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    LOG_DBG("LSM6DSOX-Sensor initialisiert (Wake-Up-Interrupt aktiv).");

    return 0;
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

    LOG_DBG("Daten bereit");

    return 0;
}

int shock_set_sensitivity(uint8_t level)
{
    if (!i2c_is_ready_dt(&accel_i2c))
    {
        return -ENODEV;
    }

    uint8_t reg_val;
    switch (level)
    {
    case 1:
        reg_val = WU_SENS_LOW;
        break;
    case 2:
        reg_val = WU_SENS_MED;
        break;
    case 3:
        reg_val = WU_SENS_HIGH;
        break;
    default:
        LOG_ERR("Ungültige Shock-Sensitivitaet: %u (erlaubt: 1..3)", level);
        return -EINVAL;
    }

    int ret = i2c_reg_write_byte_dt(&accel_i2c, WAKE_UP_THS, reg_val);
    if (ret != 0)
    {
        LOG_ERR("WAKE_UP_THS Register konnte nicht beschrieben werden (%d)", ret);
        return ret;
    }

    LOG_DBG("Erschütterungs-Sensitivitaet auf Stufe %u gesetzt (WAKE_UP_THS=0x%02x).", level, reg_val);
    return 0;
}

int shock_int_enable(bool enable)
{
    int ret;

    if (!i2c_is_ready_dt(&accel_i2c))
    {
        return -ENODEV;
    }

    if (enable)
    {
        ret = i2c_reg_write_byte_dt(&accel_i2c, TAP_CFG2, CFG2);
        if (ret != 0)
        {
            return ret;
        }
        ret = i2c_reg_write_byte_dt(&accel_i2c, MD1_CFG, MD1_WU);
        if (ret != 0)
        {
            return ret;
        }
        if (gpio_is_ready_dt(&accel_int1))
        {
            ret = gpio_pin_interrupt_configure_dt(&accel_int1, GPIO_INT_EDGE_TO_ACTIVE);
            if (ret < 0)
            {
                return ret;
            }
        }
        LOG_DBG("Erschütterungs-Interrupt (Wake-Up) aktiviert.");
    }
    else
    {
        if (gpio_is_ready_dt(&accel_int1))
        {
            ret = gpio_pin_interrupt_configure_dt(&accel_int1, GPIO_INT_DISABLE);
            if (ret < 0)
            {
                return ret;
            }
        }
        ret = i2c_reg_write_byte_dt(&accel_i2c, MD1_CFG, MD1_OFF);
        if (ret != 0)
        {
            return ret;
        }
        ret = i2c_reg_write_byte_dt(&accel_i2c, TAP_CFG2, CFG2_NO_INT);
        if (ret != 0)
        {
            return ret;
        }
        LOG_DBG("Erschütterungs-Interrupt (Wake-Up) deaktiviert.");
    }

    return 0;
}

int shock_set_power(bool active)
{
    if (!i2c_is_ready_dt(&accel_i2c))
    {
        return -ENODEV;
    }

    uint8_t val = active ? CTRL1 : CTRL1_OFF;
    int ret = i2c_reg_write_byte_dt(&accel_i2c, CTRL1_XL, val);
    if (ret != 0)
    {
        LOG_ERR("CTRL1_XL Power-Mode konnte nicht gesetzt werden (%d)", ret);
        return ret;
    }

    LOG_DBG("LSM6DSOX Accelerometer %s.", active ? "aktiviert (52 Hz)" : "in Power-Down versetzt");
    return 0;
}