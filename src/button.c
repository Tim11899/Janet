// Siehe Dokumentation in button.h

#include "main.h"
#include "button.h"

LOG_MODULE_REGISTER(button, LOG_LEVEL_INF); // Logging im Seriellen Monitor

#define button_1 DT_ALIAS(btn1)                                              // PinAbstraktion für Tatster (app.overlay)
static const struct gpio_dt_spec button = GPIO_DT_SPEC_GET(button_1, gpios); // Erzeugt eine Struktur um den Interrupt zu konfigurieren

static struct gpio_callback button_data;    // Callback Struktur für Interrupt
static struct k_work_delayable button_time; // Timer Struktur

#define debounce 50                      // Software-Entprellzeit (in ms)
#define long_press 2000                  // Schwelle für langen Tastendruck (in ms)
static int64_t button_press_time = 0;    // Zeitstempel des Tastendrucks (in ms)
static bool long_press_detected = false; // Flag, um zu erkennen, ob ein langer Tastendruck erkannt wurde

// Interrupt-Service-Routine wird automatisch ausgeführt wenn Taster betätigt wird
static void button_isr(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
        int64_t now = k_uptime_get(); // aktuelle Zeit in ms

        if (now - button_press_time < debounce)
        {
                LOG_INF("Taster-Interrupt ignoriert (Entprellung)");
                return;
        }
        button_press_time = now;

        if (gpio_pin_get_dt(&button) > 0)
        {
                LOG_WRN("Taster wurde gedrückt");
                long_press_detected = false;                       // Flag reset
                k_work_schedule(&button_time, K_MSEC(long_press)); // Timer starten
        }
        else
        {
                LOG_INF("Taster wurde losgelassen");
                k_work_cancel_delayable(&button_time); // Timer abbrechen
                if (!long_press_detected)              // Wurde nach einem langen oder kurzen Tastendruck losgelassen?
                {
                        LOG_INF("Kurzer Tastendruck erkannt!");
                        main_set_wakeup_reason(button_short);	// Aufwachgrund für sleep
                        trigger_system_wakeup();
                }
        }
}

static void button_long_press_handler(struct k_work *work)
{
        if (gpio_pin_get_dt(&button) > 0) // Taster wird noch gedrückt?
        {
                LOG_INF("Langer Tastendruck erkannt!");
                long_press_detected = true;
                main_set_wakeup_reason(button_long);	// Aufwachgrund für sleep
                trigger_system_wakeup();
        }
        else
        {
                LOG_INF("Taster wurde losgelassen bevor langer Tastendruck erkannt wurde");
        }
}


int button_init()
{
        int ret;
        if (!device_is_ready(button.port)) // überprüft ob Treiber erfolgreich geladen wurde
        {
                LOG_ERR("Taster nicht bereit!");
                return -ENODEV;
        }

        ret = gpio_pin_configure_dt(&button, GPIO_INPUT);	// Konfiguriert den Tatser als Input
        if (ret != 0)
        {
                LOG_ERR("Fehler %d beim Konfigurieren des Tasters!", ret);
                return ret;
        }

        ret = gpio_pin_interrupt_configure_dt(&button, GPIO_INT_EDGE_BOTH);	// Konfiguriert auf welche Flanke der Interrupt achten soll
        if (ret != 0)
        {
                LOG_ERR("Fehler %d beim Konfigurieren des Taster-Interrupts!", ret);
                return ret;
        }

        gpio_init_callback(&button_data, button_isr, BIT(button.pin));	// fügt die button_isr() Funktion dem Taster Interrupt hinzu
        ret = gpio_add_callback(button.port, &button_data);
        if (ret != 0)
        {
                LOG_ERR("Fehler %d beim Hinzufügen des Taster-Callbacks!", ret);
                return ret;
        }

        k_work_init_delayable(&button_time, button_long_press_handler); // Initialisiert den Delayable Work für die Verarbeitung des langen Tastendrucks
        LOG_INF("Taster initialisiert (Pin: %d)", button.pin);

        return 0;
}