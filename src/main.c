#include "main.h"
#include "button.h"
#include "led.h"
#include "hall.h"
#include "shock.h"
#include "temp.h"
#include "akku.h"
#include "gps.h"
#include "flash.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF); // Für Logging in diesem Modul (main.c) registrieren

// Globale Zustandsvariablen
static enum WakeupReason wakeup_reason = none;
// static struct hall_data hall;
// static struct shock_data shock;
// static struct akku_data akku;
// double avg_temp;
static struct gps_data gps;

enum WakeupReason main_get_wakeup_reason()
{
        return wakeup_reason;
}

void main_set_wakeup_reason(enum WakeupReason reason)
{
        static enum WakeupReason wakeup_previous = none;
        if (reason != wakeup_previous)
        {
                LOG_INF("Wakeup Reason geändert: %d", reason);
                wakeup_previous = reason;
        }
        wakeup_reason = reason;
}

// Hauptschleife
int main()
{
        LOG_INF("===============================");
        LOG_INF(" JANET Multi-Tracker gestartet");
        LOG_INF("===============================");

        int ret;

        // ret = button_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der Taster-Initialisierung: %d", ret);
        //         return ret;
        // }

        // ret = led_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der LED-Initialisierung: %d", ret);
        //         return ret;
        // }

        // ret = hall_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der Hall-Sensor-Initialisierung: %d", ret);
        //         return ret;
        // }

        // ret = shock_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der Accel-Sensor-Initialisierung: %d", ret);
        //         return ret;
        // }

        // ret = shock_int_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der Accel-Interrupt-Sensor-Initialisierung: %d", ret);
        //         return ret;
        // }

        // ret = akku_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der ADC-Initialisierung: %d", ret);
        //         return ret;
        // }

        ret = gps_init();
        if (ret != 0)
        {
                LOG_ERR("Fehler bei der GPS-Initialisierung: %d", ret);
                return ret;
        }

        ret = flash_init();
        if (ret != 0)
        {
                LOG_ERR("Fehler bei der Flash-Initialisierung: %d", ret);
                return ret;
        }
        else
        {
                print_flash();
        }

        while (1)
        {
                // switch (wakeup_reason)
                // {
                // case none:
                //         break;
                // case scheduled:
                // case button_short:
                //         LOG_INF("button_short");
                //         led_off(LED_ALL);
                //         ret = get_location(&gps, K_SECONDS(300));

                //         if (ret == 0 && gps.has_fix)
                //         {
                //                 LOG_INF("Breitengrad: %.6f, Längengrad: %.6f, Genauigkeit: %.1f m", gps.latitude, gps.longitude, (double)gps.accuracy);
                //         }
                //         else
                //         {
                //                 LOG_ERR("GPS-Fehler: %d", ret);
                //         }
                //         break;
                // case button_long:
                //         LOG_INF("button_long");
                //         led_off(LED_ALL);

                //         break;
                // case threshold:
                //         LOG_WRN("Geraet ist gefallen");
                //         led_blink(LED_ALL, 500);
                //         break;
                // default:
                //         break;
                // }
                // main_set_wakeup_reason(none);
                // k_msleep(1000); // Sleep für Seriellen Monitor

                ret = get_location(&gps, K_SECONDS(300));
                if (ret == 0 && gps.has_fix)
                {
                        LOG_INF("Breitengrad: %.6f, Längengrad: %.6f, Genauigkeit: %.1f m, Uhrzeit: %02d:%02d", gps.latitude, gps.longitude, (double)gps.accuracy,gps.hour,gps.minute);
                        save_2_flash(&gps);
                }
                else
                {
                        LOG_WRN("GPS-Fehler: %d", ret);
                        save_2_flash(&gps);
                }
                k_sleep(K_MINUTES(5));
        }
}