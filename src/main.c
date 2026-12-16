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

// Globale Zustandsvariablen
static enum WakeupReason wakeup_reason = none;
// static struct hall_data hall;
// static struct shock_data shock;
// static struct akku_data akku;
// double avg_temp;
static struct gps_data gps;
static struct time_data time;

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF); // Für Logging in diesem Modul (main.c) registrieren

K_SEM_DEFINE(system_wakeup_sem, 0, 1); // Semaphor für Power Management

// Funktion um nRF aufzuwecken
void trigger_system_wakeup()
{
        k_sem_give(&system_wakeup_sem);
}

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

// Beispielhafte Zeitplanstruktur
struct schedule_entry
{
        uint8_t hour;
        uint8_t minute;
};

static const struct schedule_entry schedule[] = {
    {.hour = 12, .minute = 0},
    {.hour = 18, .minute = 0},

};

#define SCHEDULE_COUNT (sizeof(schedule) / sizeof(schedule[0]))

// dynamische Wartezeit zum aufwachen berechnen
static uint32_t calc_2_next_schedule()
{
        struct time_data now;
        if (get_current_time(&now) != 0)
        {
                // Falls Zeit noch nicht synchronisiert
                return 60;
        }

        // Aktuelle Uhrzeit berechnen in Sekunden seit Mitternacht
        uint32_t current_sec_day = (now.hour * 3600) + (now.minute * 60) + now.second;
        uint32_t min_secs_wait = 0xFFFFFFFF;

        for (int i = 0; i < SCHEDULE_COUNT; i++)
        {
                uint32_t schedule_time = (schedule[i].hour * 3600) + (schedule[i].minute * 60);
                if (schedule_time > current_sec_day)
                {
                        // Zeitpunkt liegt noch in Zukunft
                        uint32_t diff = schedule_time - current_sec_day;
                        if (diff < min_secs_wait)
                        {
                                min_secs_wait = diff;
                        }
                }
                else
                {
                        // Zeitpunkt war schon (+24h)
                        uint32_t diff = (24 * 3600 - current_sec_day) + schedule_time;
                        if (diff < min_secs_wait)
                        {
                                min_secs_wait = diff;
                        }
                }
        }
        return min_secs_wait;
}

// Hauptschleife
int main()
{
        LOG_INF("===============================");
        LOG_INF(" JANET Multi-Tracker gestartet");
        LOG_INF("===============================");

        int ret;

        time_init();

        LOG_INF("Setze manuelle Startzeit für Testbetrieb (12:00:00 UTC)...");
        set_time_utc(2026, 12, 15, 12, 0, 0);

        ret = button_init();
        if (ret != 0)
        {
                LOG_ERR("Fehler bei der Taster-Initialisierung: %d", ret);
                return ret;
        }

        ret = led_init();
        if (ret != 0)
        {
                LOG_ERR("Fehler bei der LED-Initialisierung: %d", ret);
                return ret;
        }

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

        while (1)
        {
                // GPS-Fix holen
                ret = get_location(&gps);
                if (ret == 0 && gps.has_fix)
                {
                        LOG_INF("Breitengrad: %.6f, Längengrad: %.6f, Genauigkeit: %.1f m", gps.latitude, gps.longitude, (double)gps.accuracy);
                        get_current_time(&time);
                }
                else
                {
                        LOG_WRN("GPS-Fehler: %d", ret);
                }

                // Aktuelle Uhrzeit ausgeben
                LOG_INF("Uhrzeit: %.02d:%.02d", time.hour, time.minute);
                LOG_INF("Datum: %.02d.%.02d.%.04d", time.day, time.month, time.year);
                LOG_INF("%s", time.is_dst ? "MESZ" : "MEZ");

                // Dynamischen Timeout berechnen
                uint32_t sleep_seconds = calc_2_next_schedule();
                LOG_INF("Nächster Zeitplan in %u Sekunden (~%u Minuten).", sleep_seconds, sleep_seconds / 60);

                // Warten
                ret = k_sem_take(&system_wakeup_sem, K_SECONDS(sleep_seconds));

                if (ret == 0)
                {
                        LOG_INF("Aufwachen durch Interrupt");
                        if (wakeup_reason == button_short)
                        {
                                LOG_INF("Button kurz");
                        }
                        if (wakeup_reason == button_long)
                        {
                                LOG_INF("Button lang");
                        }
                }
                else
                {
                        LOG_INF("Planmäßiges Aufwachen");
                }
        }
}