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
#include "sms.h"

#define HANDYNUMMER "+491604628520"
#define HANDYNUMMER2 "+491738911605"

// Globale Zustandsvariablen
static enum State state = boot;
static enum WakeupReason wakeup_reason = none;
static struct init_status hw_status;
// static struct schedule_config schedule = {
//     .count = 1,
//     .entries = {
//         {.hour = 12, .minute = 0}}

// };
static struct device_config config;
// static struct hall_data hall;
// static struct shock_data shock;
// static struct akku_data akku;
// double avg_temp;
// static struct gps_data gps;
// static struct time_data time;

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF); // Für Logging in diesem Modul (main.c) registrieren

K_SEM_DEFINE(system_wakeup_sem, 0, 1); // Semaphor für Power Management

// Funktion um nRF aufzuwecken
void trigger_system_wakeup()
{
        k_sem_give(&system_wakeup_sem);
}

// enum WakeupReason main_get_wakeup_reason()
// {
//         return wakeup_reason;
// }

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

void main_set_state(enum State new_state)
{
        state = new_state;
}

// Hauptschleife
int main()
{
        int ret = 0;
        while (1)
        {
                switch (state)
                {
                case boot:
                {
                        ret = led_init();
                        hw_status.led_ok = (ret == 0);
                        if (hw_status.led_ok)
                        {
                                led_blink(LED_GN, 1000);
                        }

                        ret = button_init();
                        hw_status.button_ok = (ret == 0);

                        ret = hall_init();
                        hw_status.hall_ok = (ret == 0);

                        ret = hall_int_init();
                        hw_status.hall_int_ok = (ret == 0);

                        ret = shock_init();
                        hw_status.shock_ok = (ret == 0);

                        ret = shock_int_init();
                        hw_status.shock_int_ok = (ret == 0);

                        ret = akku_init();
                        hw_status.akku_ok = (ret == 0);
                        if (!hw_status.akku_ok)
                        {
                                LOG_ERR("Akku Init fehlerhaft %d", ret);
                                main_set_state(error);
                        }

                        ret = flash_init();
                        hw_status.flash_ok = (ret == 0);
                        if (!hw_status.flash_ok)
                        {
                                LOG_ERR("Flash Init fehlerhaft %d", ret);
                                main_set_state(error);
                        }

                        print_config(&config);
                        sms_set_config_ptr(&config);

                        time_init();

                        ret = gps_init();
                        hw_status.gps_ok = (ret == 0);
                        if (!hw_status.gps_ok)
                        {
                                LOG_ERR("GPS Init fehlerhaft %d", ret);
                                main_set_state(error);
                        }

                        ret = sms_module_init();
                        hw_status.sms_ok = (ret == 0);
                        if (!hw_status.sms_ok)
                        {
                                LOG_ERR("SMS Init fehlerhaft %d", ret);
                                main_set_state(error);
                        }

                        main_set_state(first_connect);
                        hw_status.led_ok = (ret == 0);
                        led_off(LED_GN);
                        break;
                }
                case first_connect:

                {
                        led_blink(LED_GN, 1000);

                        /* 1. LTE-Verbindung aufbauen */
                        int ret = lte_lc_connect();
                        if (ret != 0)
                        {
                                LOG_ERR("LTE-Verbindung fehlgeschlagen (%d)", ret);
                                main_set_state(error);
                                break;
                        }
                        LOG_INF("LTE verbunden!");

                        /* 2. Systemzeit ueber Mobilfunknetz (NITZ / Modem) synchronisieren */
                        int64_t unix_time_ms = 0;
                        int time_ret = -EAGAIN;

                        /* Kurz warten/wiederholen, da das Modem die NITZ-Zeit nach Connect oft minimal verzoegert liefert */
                        for (int attempt = 0; attempt < 5; attempt++)
                        {
                                time_ret = date_time_now(&unix_time_ms);
                                if (time_ret == 0)
                                {
                                        break;
                                }
                                k_msleep(500);
                        }

                        if (time_ret == 0)
                        {
                                set_time_unix(unix_time_ms / 1000);
                                LOG_INF("Systemzeit erfolgreich ueber Mobilfunknetz gesetzt:");
                                print_current_time();
                        }
                        else
                        {
                                LOG_WRN("Konnte Netzzeit noch nicht abrufen (%d) - nutze spaeter GPS-Zeit.", time_ret);
                        }

                        /* 3. SMS-Listener starten (Modem ist jetzt bereit) */
                        if (sms_module_init() != 0)
                        {
                                LOG_ERR("SMS-Modul konnte nicht gestartet werden!");
                                hw_status.sms_ok = false;
                                main_set_state(error);
                                break;
                        }
                        hw_status.sms_ok = true;

                        /* Gruen dauerhaft an (vorher led_off, damit blink_timer sauber stoppt) */
                        led_off(LED_ALL);
                        led_on(LED_GN);

                        LOG_INF("Warte 10 Minuten auf Konfigurations-SMS...");

                        /* 4. 10-Minuten-Timer starten (600.000 ms) */
                        int64_t end_time_ms = k_uptime_get() + (10 * 60 * 1000);

                        while (k_uptime_get() < end_time_ms)
                        {
                                int64_t remaining_ms = end_time_ms - k_uptime_get();
                                if (remaining_ms <= 0)
                                {
                                        break;
                                }

                                /* Schlaeft bis zum Timer-Ablauf oder bis eine SMS-Aktion weckt */
                                k_sem_take(&system_wakeup_sem, K_MSEC(remaining_ms));

                                char sender[PHONE_NUM_MAX_LEN] = {0};
                                enum sms_action act = sms_get_pending_action(sender, sizeof(sender));

                                if (act == SMS_ACT_REBOOT)
                                {
                                        LOG_WRN("Reboot per SMS angefordert!");
                                        k_msleep(500);
                                        sys_reboot(SYS_REBOOT_COLD);
                                }
                                else if (act == SMS_ACT_GET_POS)
                                {
                                        struct gps_data gps = {0};
                                        char msg[160];

                                        if (hw_status.gps_ok && get_location(&gps) == 0 && gps.has_fix)
                                        {
                                                snprintf(msg, sizeof(msg),
                                                         "%s POS: %.6f, %.6f (+/- %.1fm)",
                                                         config.device_name, gps.latitude, gps.longitude, (double)gps.accuracy);
                                        }
                                        else
                                        {
                                                snprintf(msg, sizeof(msg), "%s POS: Kein GPS-Fix verfuegbar", config.device_name);
                                        }
                                        sms_send_message(sender, msg);
                                }
                                else if (act == SMS_ACT_GET_STATUS)
                                {
                                        struct akku_data akku = {0};
                                        struct shock_data shock = {0};
                                        char msg[200];

                                        if (hw_status.akku_ok)
                                        {
                                                akku_read(&akku);
                                        }
                                        if (hw_status.shock_ok)
                                        {
                                                shock_read(&shock);
                                        }

                                        snprintf(msg, sizeof(msg),
                                                 "%s STATUS: Akku %.0f%% | T %.1fC | Alarm:%s | Sens S:%d SL:%d H:%d T:%d | HW F:%d S:%d H:%d G:%d",
                                                 config.device_name,
                                                 akku.percent,
                                                 shock.temp,
                                                 config.alarm_enabled ? "AN" : "AUS",
                                                 config.shock_enabled,
                                                 config.slope_enabled,
                                                 config.hall_enabled,
                                                 config.temp_enabled,
                                                 hw_status.flash_ok,
                                                 hw_status.shock_ok,
                                                 hw_status.hall_ok,
                                                 hw_status.gps_ok);
                                        sms_send_message(sender, msg);
                                }
                        }

                        /* 5. Timer abgelaufen -> Sensoren gemaess aktiver Konfiguration scharfschalten */
                        LOG_INF("First Connect beendet. Uebernehme Konfiguration:");
                        print_config(&config);

                        if (hw_status.shock_ok && hw_status.shock_int_ok)
                        {
                                shock_set_sensitivity(config.shock_sensitivity);
                                shock_int_enable(config.shock_enabled);
                                shock_set_power(config.shock_enabled || config.slope_enabled);
                        }

                        if (hw_status.hall_ok && hw_status.hall_int_ok)
                        {
                                hall_int_enable(config.hall_enabled);
                        }

                        /* 6. In den naechsten Zustand wechseln */
                        led_off(LED_ALL);
                        main_set_state(sleep);
                        break;
                }
        

                default:
                        break;
                }
        }
}