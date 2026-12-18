// Siehe Dokumentation in akku.h

#include "main.h"
#include "akku.h"

LOG_MODULE_REGISTER(akku, LOG_LEVEL_INF); // Logging für Seriellen Monitor

#define akkupin DT_ALIAS(accupin) // Alsias aus dem Devicetree hinterlegen um später im Devicetree den GPIO anzupassen ohne diesen Code zu verändern

#define OFF 0 // für weniger Magicnumbers :)
#define ON 1
#define R1 68
#define R2 100

#define AKKU_AVAERAGE 10

static const struct gpio_dt_spec akku_pin = GPIO_DT_SPEC_GET(akkupin, gpios);     // Legt eine Struktur für den Pin an der den Mosfet schaltet an damit diese exakt angesprochen werden kann
static const struct adc_dt_spec akku_adc = ADC_DT_SPEC_GET(DT_PATH(zephyr_user)); // Legt eine Struktur für den ADC an

// Hilfsfunktion für Prozentausgabe
static uint8_t akku_percent(uint16_t voltage)
{
    if (voltage >= 3290)
        return 100;
    else if (voltage >= 3260)
        return 90;
    else if (voltage >= 3230)
        return 80;
    else if (voltage >= 3190)
        return 70;
    else if (voltage >= 3160)
        return 60;
    else if (voltage >= 3130)
        return 50;
    else if (voltage >= 3100)
        return 40;
    else if (voltage >= 3060)
        return 30;
    else if (voltage >= 3030)
        return 20;
    else
        return 10;
}

int akku_init()
{
    if (!gpio_is_ready_dt(&akku_pin))
    {
        LOG_ERR("Akkupin nicht bereit");
        return -ENODEV;
    }

    int ret;
    ret = gpio_pin_configure_dt(&akku_pin, GPIO_OUTPUT_INACTIVE);
    if (ret != 0)
    {
        LOG_ERR("Fehler %d beim Konfigurieren des Akkupins!", ret);
        return ret;
    }

    LOG_DBG("Akkupin initialisiert (Pin: %d)", akku_pin.pin);

    if (!adc_is_ready_dt(&akku_adc))
    {
        LOG_ERR("ADC nicht bereit");
        return -ENODEV;
    }

    ret = adc_channel_setup_dt(&akku_adc);
    if (ret != 0)
    {
        LOG_ERR("Fehler %d beim Einrichten des ADCs!", ret);
        return ret;
    }

    LOG_DBG("ADC initialisiert");

    return 0;
}

int akku_read(struct akku_data *data)
{
    int ret;
    int16_t raw_val;
    int32_t val_mv;
    int32_t sum_val = 0;

    if (data == NULL)
    {
        return -EINVAL;
    }

    ret = gpio_pin_set_dt(&akku_pin, ON); // Mosfet einschalten
    if (ret != 0)
    {
        LOG_ERR("Fehler %d beim Einschalten des Akkupins!", ret);
        return ret;
    }
    else
        LOG_DBG("Akkupin eingeschaltet");

    k_usleep(100); // Kurz abwarten das sich alles stabilisiert

    struct adc_sequence sequence = {
        .buffer = &raw_val,
        .buffer_size = sizeof(raw_val),
    };

    ret = adc_sequence_init_dt(&akku_adc, &sequence);
    if (ret != 0)
    {
        LOG_ERR("Fehler %d beim Initialisieren der ADC-Sequenz", ret);
        gpio_pin_set_dt(&akku_pin, OFF);
        return ret;
    }

    for (int i = 0; i < AKKU_AVAERAGE; i++)
    {
        ret = adc_read_dt(&akku_adc, &sequence);
        if (ret != 0)
        {
            LOG_ERR("Fehler %d beim Auslesen", ret);
            gpio_pin_set_dt(&akku_pin, OFF);
            return ret;
        }
        sum_val += raw_val;
        k_usleep(25);
    }

    gpio_pin_set_dt(&akku_pin, OFF);
    LOG_DBG("Akkupin ausgeschaltet");

    int16_t avg_raw = (int16_t)(sum_val / AKKU_AVAERAGE);
    val_mv = (int32_t)avg_raw;
    ret = adc_raw_to_millivolts_dt(&akku_adc, &val_mv);
    if (ret != 0)
    {
        LOG_ERR("Fehler %d bei der Millivolt umrechnung", ret);
        return ret;
    }

    uint16_t bat_voltage_mv = (uint16_t)((val_mv * (R1 + R2)) / R2);

    data->voltage_mv = bat_voltage_mv;
    data->percent = akku_percent(bat_voltage_mv);

    return 0;
}