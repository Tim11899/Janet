#include "main.h"
#include "button.h"
#include "led.h"
#include "hall.h"
#include "shock.h"
#include "temp.h"
#include "akku.h"
#include "gps.h"
#include "flash.h"
#include "time.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF); // Für Logging in diesem Modul (main.c) registrieren

// Globale Zustandsvariablen
static enum WakeupReason wakeup_reason = none;
// static struct hall_data hall;
// static struct shock_data shock;
// static struct akku_data akku;
// double avg_temp;
static struct gps_data gps;
static struct time_data time;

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

        // ret = flash_init();
        // if (ret != 0)
        // {
        //         LOG_ERR("Fehler bei der Flash-Initialisierung: %d", ret);
        //         return ret;
        // }
        // else
        // {
        //         print_flash();
        // }

        time_init();
        // TEMPORÄR OHNE SIM-KARTE: Manuelle Startzeit zum Testen setzen
        // (Sobald LTE läuft, entfällt diese Zeile und die Zeit kommt automatisch vom Netz)
        LOG_INF("Setze manuelle Startzeit für Testbetrieb (12:00:00 UTC)...");
        set_time_utc(2026, 12, 15, 12, 0, 0);

        while (1)
        {

                ret = get_location(&gps);
                if (ret == 0 && gps.has_fix)
                {
                        LOG_INF("Breitengrad: %.6f, Längengrad: %.6f, Genauigkeit: %.1f m", gps.latitude, gps.longitude, (double)gps.accuracy);
                }
                else
                {
                        LOG_WRN("GPS-Fehler: %d", ret);
                }

                ret = get_current_time(&time);
                if (ret == 0)
                {
                        LOG_INF("Uhrzeit: %.02d:%.02d", time.hour, time.minute);
                        LOG_INF("Datum: %.02d.%.02d.%d", time.day, time.month, time.year);
                        LOG_INF("%s", time.is_dst ? "MESZ" : "MEZ");
                }
                else
                {
                        LOG_WRN("Zeit-Fehler: %d", ret);
                }
                k_sleep(K_MINUTES(1));
        }
}