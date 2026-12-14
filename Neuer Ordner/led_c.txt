// Siehe Dokumentation in led.h

#include "main.h"
#include "led.h"

LOG_MODULE_REGISTER(led, LOG_LEVEL_INF);	// Loggimg für Seriellen Monitor

#define ledgn DT_ALIAS(ledgn)	// Alsias aus dem Devicetree hinterlegen um später im Devicetree den GPIO anzupassen ohne diesen Code zu verändern
#define ledrt DT_ALIAS(ledrt)

#define OFF 0	// für weniger Magicnumbers :)
#define ON 1

static const struct gpio_dt_spec led_gn = GPIO_DT_SPEC_GET(ledgn, gpios);	// Legt eine Struktur für die LED an damit diese exakt angesprochen werden kann
static const struct gpio_dt_spec led_rt = GPIO_DT_SPEC_GET(ledrt, gpios);

static struct k_work_delayable blink_timer;	// Struktur für den blink Timer
static enum led_id active_led;	// Enumeration für die Abstraktion bzw. leichtere Lesbarkeit des Programms
static int blink_interval_ms = 0;	// Hilfsvariable für das blink Intervall

// Funktion um die übergebenen Parameter zu speichern
int led_blink(enum led_id led, int interval_ms)
{
    if (interval_ms == 0)
    {
        return -EINVAL;
    }

    k_work_cancel_delayable(&blink_timer);

    active_led = led;
    blink_interval_ms = interval_ms,

    k_work_reschedule(&blink_timer, K_NO_WAIT); // ruft intern die handler funktion auf

    return 0;
}

// rekursive funktion welche die aus der blink funktion gespeicherten variablen benutzt um das blinken auszuführen
// benötigt halbe Periodendauer (500ms = 1Hz)
static void bink_handler(struct k_work *work) 
{
    if (active_led == LED_RT || active_led == LED_ALL)
    {
        LOG_INF("LED rot toggelt");
        gpio_pin_toggle_dt(&led_rt);
    }

    if (active_led == LED_GN || active_led == LED_ALL)
    {
        LOG_INF("LED gruen toggelt");
        gpio_pin_toggle_dt(&led_gn);
    }
    // toggelt die LEDS Aus -> An oder An -> Aus

    if (blink_interval_ms > 0)
    {
        k_work_reschedule(&blink_timer, K_MSEC(blink_interval_ms));
        // solange das intervall >0 ist ruft die funktion sich selbst auf
        // und alles ohne den uC warten zulassen dank workqueue
    }
}

int led_off(enum led_id led)
{
    k_work_cancel_delayable(&blink_timer);
    blink_interval_ms = 0;

    if (led == LED_RT)
    {
        LOG_INF("LED rot aus");
        return gpio_pin_set_dt(&led_rt, OFF);
    }

    if (led == LED_GN)
    {
        LOG_INF("LED gruen aus");
        return gpio_pin_set_dt(&led_gn, OFF);
    }

    if (led == LED_ALL)
    {
        LOG_INF("Alle LEDs aus");
        gpio_pin_set_dt(&led_rt, OFF);
        return gpio_pin_set_dt(&led_gn, OFF);
    }

    return -EINVAL;
}

int led_on(enum led_id led)
{
    if (led == LED_RT)
    {
        LOG_INF("LED rot an");
        return gpio_pin_set_dt(&led_rt, ON);
    }

    if (led == LED_GN)
    {
        LOG_INF("LED gruen an");
        return gpio_pin_set_dt(&led_gn, ON);
    }

    if (led == LED_ALL)
    {
        LOG_INF("Alle LEDs an");
        gpio_pin_set_dt(&led_rt, ON);
        return gpio_pin_set_dt(&led_gn, ON);
    }

    return -EINVAL;
}

int led_init()
{
    if (!gpio_is_ready_dt(&led_gn) || !gpio_is_ready_dt(&led_rt))
    {
        LOG_ERR("LEDs nicht bereit");
        return -ENODEV;
    }

    int ret;
    ret = gpio_pin_configure_dt(&led_gn, GPIO_OUTPUT_INACTIVE);
    if (ret != 0)
    {
        LOG_ERR("Fehler %d beim Konfigurieren der LED gruen!", ret);
        return ret;
    }
    ret = gpio_pin_configure_dt(&led_rt, GPIO_OUTPUT_INACTIVE);
    if (ret != 0)
    {
        LOG_ERR("Fehler %d beim Konfigurieren der LED rot!", ret);
        return ret;
    }

    k_work_init_delayable(&blink_timer, bink_handler);
    LOG_INF("LED rot initialisiert (Pin: %d)", led_rt.pin);
    LOG_INF("LED gruen initialisiert (Pin: %d)", led_gn.pin);

    return 0;
}