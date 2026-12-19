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
#define MESSAGE_WINDOW_MS (60 * 1000) // 60 Sekunden Empfangsfenster für gepufferte SMS
#define AKKU_INTERVAL K_HOURS(1)

// Globale Zustandsvariablen
static enum State state = boot;
static enum WakeupReason wakeup_reason = none;
static enum ThresholdReason threshold_reason = none_thr;
static struct init_status hw_status;
static struct device_config config;
static struct k_work_delayable accu_periodic_work;
static bool noch_im_sleep = false;
static bool akku_warnung_raus = false;
static struct akku_data akku = {0};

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
        wakeup_reason = reason;
}

enum ThresholdReason main_get_threshold_reason()
{
        return threshold_reason;
}

void main_set_threshold_reason(enum ThresholdReason reason)
{
        threshold_reason = reason;
}

void main_set_state(enum State new_state)
{
        state = new_state;
}

static void accu_periodic_handler(struct k_work *work)
{
        ARG_UNUSED(work);
        akku_read(&akku);
        if (akku.percent == config.accu_threshold)
        {
                main_set_wakeup_reason(threshold);
                main_set_threshold_reason(akku_thr);
                trigger_system_wakeup();
        }

        if (noch_im_sleep && !akku_warnung_raus)
        {
                k_work_reschedule(&accu_periodic_work, AKKU_INTERVAL);
        }
}

// Hauptschleife
int main()
{
        LOG_INF("              .---------.                                 ");
        LOG_INF("            .'  .-----.  '.                               ");
        LOG_INF("               /  .-.  \\                                  ");
        LOG_INF("                 '---'                                    ");
        LOG_INF("                                                          ");
        LOG_INF("     ##         #######       ##     ##  ######### ###########");
        LOG_INF("     ##        #########      ###    ##  ##            ###    ");
        LOG_INF("     ##       ###     ###     ####   ##  ##            ###    ");
        LOG_INF("     ##      ###  .-.  ###    ## ##  ##  ##            ###    ");
        LOG_INF("     ##      ### (o ^) ###    ##  ## ##  #######       ###    ");
        LOG_INF("     ##     ####  \\ /  ####   ##   ####  ##            ###    ");
        LOG_INF(" ##  ##     #####  v  #####   ##    ###  ##            ###    ");
        LOG_INF(" ##  ##    ######     ######  ##     ##  ##            ###    ");
        LOG_INF("  ####    ######       ###### ##     ##  #########     ###    ");

        int ret = 0;

        k_work_init_delayable(&accu_periodic_work, accu_periodic_handler);

        while (1)
        {
                switch (state)
                {
                case boot:
                {
                        LOG_INF("Boot Case");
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

                        load_config(&config);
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
                        led_off(LED_ALL);
                        break;
                }
                case first_connect:

                {
                        LOG_INF("firstconnect case");
                        led_blink(LED_GN, 1000);

                        // 1. LTE-Verbindung aufbauen
                        int ret = lte_lc_connect();
                        if (ret != 0)
                        {
                                LOG_ERR("LTE-Verbindung fehlgeschlagen (%d)", ret);
                                break;
                        }
                        LOG_DBG("LTE verbunden!");

                        // 2. Systemzeit über Mobilfunknetz (NITZ / Modem) synchronisieren
                        int64_t unix_time_ms = 0;
                        int time_ret = -EAGAIN;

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
                                LOG_DBG("Systemzeit erfolgreich über Mobilfunknetz gesetzt:");
                                print_current_time();
                        }
                        else
                        {
                                LOG_WRN("Konnte Netzzeit noch nicht abrufen (%d) - nutze später GPS-Zeit.", time_ret);
                        }

                        // 3. SMS-Listener starten (Modem ist jetzt bereit)
                        if (sms_module_init() != 0)
                        {
                                LOG_ERR("SMS-Modul konnte nicht gestartet werden!");
                                hw_status.sms_ok = false;
                                main_set_state(error);
                                break;
                        }
                        hw_status.sms_ok = true;

                        // Grün daürhaft an (vorher led_off, damit blink_timer sauber stoppt)
                        led_off(LED_ALL);
                        led_on(LED_GN);

                        LOG_INF("Warte 10 Minuten auf Konfigurations-SMS (oder 'START' zum überspringen)...");

                        // 4. 10-Minuten-Timer starten (600.000 ms)
                        int64_t end_time_ms = k_uptime_get() + (10 * 60 * 1000);

                        while (k_uptime_get() < end_time_ms)
                        {
                                int64_t remaining_ms = end_time_ms - k_uptime_get();
                                if (remaining_ms <= 0)
                                {
                                        break;
                                }

                                // Schläft bis zum Timer-Ablauf oder bis eine SMS-Aktion (START/REBOOT) weckt
                                k_sem_take(&system_wakeup_sem, K_MSEC(remaining_ms));

                                enum sms_action act = sms_get_pending_action(NULL, 0);

                                if (act == SMS_ACT_START)
                                {
                                        LOG_INF("START per SMS empfangen -> überspringe restliche Wartezeit.");
                                        break;
                                }
                                else if (act == SMS_ACT_REBOOT)
                                {
                                        LOG_WRN("Reboot per SMS angefordert!");
                                        k_msleep(500);
                                        sys_reboot(SYS_REBOOT_COLD);
                                }
                        }

                        // 5. Sensoren gemäss aktiver Konfiguration scharfschalten
                        LOG_DBG("First Connect beendet. übernehme Konfiguration:");
                        print_config(&config);

                        char msg[240];
                        snprintf(msg, sizeof(msg),
                                 "Hardware Information %s\n"
                                 "Knopf: %s\n"
                                 "LEDs: %s\n"
                                 "Speicher: %s\n"
                                 "Akkusensor: %s\n"
                                 "Magnet-Sensor: %s\n"
                                 "Neigungssensor: %s\n"
                                 "Erschuetterungssensor: %s\n"
                                 "GPS: %s\n"
                                 "SMS: %s",
                                 config.device_name,
                                 hw_status.button_ok ? "OK" : "FEHLER",
                                 hw_status.led_ok ? "OK" : "FEHLER",
                                 hw_status.flash_ok ? "OK" : "FEHLER",
                                 hw_status.akku_ok ? "OK" : "FEHLER",
                                 hw_status.hall_ok ? "OK" : "FEHLER",
                                 hw_status.shock_ok ? "OK" : "FEHLER",
                                 hw_status.shock_int_ok ? "OK" : "FEHLER",
                                 hw_status.gps_ok ? "OK" : "FEHLER",
                                 hw_status.sms_ok ? "OK" : "FEHLER");
                        sms_send_to_all(msg);

                        led_off(LED_ALL);
                        lte_lc_power_off();
                        main_set_state(sleep);

                        break;
                }
                case sleep:
                {
                        LOG_INF("Sleep case");
                        led_off(LED_ALL);
                        lte_lc_power_off();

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

                        if (config.alarm_enabled == false)
                        {
                                led_blink(LED_RT, 1000);
                        }

                        noch_im_sleep = true;
                        if (!akku_warnung_raus)
                        {
                                k_work_reschedule(&accu_periodic_work, AKKU_INTERVAL);
                        }

                        int64_t sleep_sec = calc_2_next_schedule(&config.schedule);
                        main_set_wakeup_reason(none);
                        k_sem_reset(&system_wakeup_sem);

                        int sem_ret;
                        if (sleep_sec > 0)
                        {
                                LOG_INF("Schlafe %lld Sekunden bis zum nächsten Zeitplan...", sleep_sec);
                                sem_ret = k_sem_take(&system_wakeup_sem, K_SECONDS(sleep_sec));
                        }
                        else
                        {
                                LOG_WRN("Kein aktiver Zeitplan / Zeit nicht synchron -> warte auf Taster oder Sensor-Interrupt.");
                                sem_ret = k_sem_take(&system_wakeup_sem, K_FOREVER);
                        }

                        // Aufwachgrund auswerten und nächsten State festlegen
                        if (sem_ret == -EAGAIN)
                        {
                                // Semaphor-Timeout abgelaufen -> geplanter Aufwachzeitpunkt erreicht
                                main_set_wakeup_reason(scheduled);
                        }

                        noch_im_sleep = false;
                        k_work_cancel_delayable(&accu_periodic_work);

                        enum WakeupReason reason = main_get_wakeup_reason();

                        switch (reason)
                        {
                        case scheduled:
                        case button_short:
                                LOG_INF("Aufgewacht: Kurzer Tastendruck -> wechsle zu message");
                                main_set_state(message);
                                break;

                        case button_long:
                                LOG_INF("Aufgewacht: Langer Tastendruck -> wechsle zu transport");
                                main_set_state(transport);
                                break;

                        case threshold:
                                LOG_WRN("Aufgewacht: Schwellwert überschritten -> wechsle zu alarm");
                                main_set_state(alarm);
                                break;

                        case none:
                        default:
                                LOG_WRN("Unbekannter Aufwachgrund (%d) -> bleibe in sleep", reason);
                                main_set_state(sleep);
                                break;
                        }

                        break;
                }
                case message:
                {
                        LOG_INF("message case");
                        led_off(LED_ALL);
                        led_blink(LED_GN, 1000);

                        // 1. LTE-Verbindung aufbaün, damit gepufferte SMS zugestellt werden können
                        int ret = lte_lc_connect();
                        if (ret != 0)
                        {
                                LOG_ERR("LTE-Verbindung in message fehlgeschlagen (%d)", ret);
                                led_off(LED_ALL);
                                lte_lc_power_off();
                                main_set_state(sleep);
                                break;
                        }

                        // Grün daürhaft an: Mobilfunk aktiv, eingehende SMS werden empfangen
                        led_off(LED_ALL);
                        led_on(LED_GN);

                        // 2. Empfangsfenster für gepufferte Konfigurations-SMS (SET ..., GET CONFIG, START, REBOOT)
                        LOG_INF("Warte %d Sekunden auf eingehende/gepufferte SMS vor Datenerfassung...", MESSAGE_WINDOW_MS / 1000);
                        int64_t end_time_ms = k_uptime_get() + MESSAGE_WINDOW_MS;

                        while (k_uptime_get() < end_time_ms)
                        {
                                int64_t remaining_ms = end_time_ms - k_uptime_get();
                                if (remaining_ms <= 0)
                                {
                                        break;
                                }

                                k_sem_take(&system_wakeup_sem, K_MSEC(remaining_ms));

                                enum sms_action act = sms_get_pending_action(NULL, 0);
                                if (act == SMS_ACT_START)
                                {
                                        LOG_INF("START per SMS empfangen -> beende Empfangsfenster vorzeitig.");
                                        break;
                                }
                                else if (act == SMS_ACT_REBOOT)
                                {
                                        LOG_WRN("Reboot per SMS angefordert!");
                                        k_msleep(500);
                                        sys_reboot(SYS_REBOOT_COLD);
                                }
                        }

                        // 3. Lokale Sensordaten gemäß (ggf. aktualisierter) Konfiguration erfassen
                        struct shock_data shock = {0};
                        struct hall_data hall = {0};
                        struct gps_data gps = {0};
                        double avg_temp = 0.0;

                        if (hw_status.akku_ok)
                        {
                                akku_read(&akku);
                        }

                        if (hw_status.shock_ok && (config.slope_enabled || config.temp_enabled))
                        {
                                // Falls Accelerometer im Power-Down war, für Messung kurz aktivieren
                                if (!config.shock_enabled && !config.slope_enabled)
                                {
                                        shock_set_power(true);
                                        k_msleep(25);
                                }
                                shock_read(&shock);
                        }

                        if (hw_status.hall_ok && (config.hall_enabled || config.temp_enabled))
                        {
                                hall_read(&hall);
                        }

                        if (config.temp_enabled && hw_status.shock_ok && hw_status.hall_ok)
                        {
                                get_temp(hall.temp, shock.temp, &avg_temp);
                        }
                        else if (config.temp_enabled && hw_status.shock_ok)
                        {
                                avg_temp = shock.temp;
                        }
                        else if (config.temp_enabled && hw_status.hall_ok)
                        {
                                avg_temp = hall.temp;
                        }

                        // 4. GNSS-Position ermitteln (LTE kurz offline schalten, damit GNSS nicht blockiert wird)
                        if (hw_status.gps_ok)
                        {
                                lte_lc_offline();
                                get_location(&gps); // Setzt bei gültigem Fix in gps.c automatisch die Systemzeit
                                ret = lte_lc_connect();
                                if (ret != 0)
                                {
                                        LOG_ERR("LTE-Wiederverbindung nach GPS fehlgeschlagen (%d)", ret);
                                        led_off(LED_ALL);
                                        lte_lc_power_off();
                                        state = config.alarm_enabled ? sleep : transport;
                                        break;
                                }
                        }

                        // Uhrzeit nur dann per Mobilfunk nachsynchronisieren, wenn kein GPS-Fix gefunden wurde
                        if (!gps.has_fix)
                        {
                                int64_t unix_time_ms = 0;
                                if (date_time_now(&unix_time_ms) == 0)
                                {
                                        set_time_unix(unix_time_ms / 1000);
                                        LOG_INF("Kein GPS-Fix -> Systemzeit per Mobilfunk-Fallback gesetzt:");
                                        print_current_time();
                                }
                                else
                                {
                                        LOG_WRN("Weder GPS-Fix noch Mobilfunk-Zeit verfügbar.");
                                }
                        }

                        // 5. Status-SMS zusammenbauen (nur aktivierte Sensoren anhängen)
                        char msg[240];
                        int offset = snprintf(msg, sizeof(msg),
                                              "%s\nAkku: %d%%",
                                              config.device_name,
                                              akku.percent);

                        if (config.temp_enabled && offset > 0 && offset < (int)sizeof(msg))
                        {
                                offset += snprintf(msg + offset, sizeof(msg) - offset,
                                                   "\nTemp: %.1fC", avg_temp);
                        }

                        if (config.slope_enabled && hw_status.shock_ok && offset > 0 && offset < (int)sizeof(msg))
                        {
                                offset += snprintf(msg + offset, sizeof(msg) - offset,
                                                   "\nNeigung: P=%.1f R=%.1f", shock.pitch, shock.roll);
                        }

                        if (config.hall_enabled && hw_status.hall_ok && offset > 0 && offset < (int)sizeof(msg))
                        {
                                offset += snprintf(msg + offset, sizeof(msg) - offset,
                                                   "\nMagnet: (%s)",
                                                   (hall.attached == 'y') ? "haftet" : "frei");
                        }

                        if (offset > 0 && offset < (int)sizeof(msg))
                        {
                                if (gps.has_fix)
                                {
                                        snprintf(msg + offset, sizeof(msg) - offset,
                                                 "\nPos: %.6f,%.6f (+/-%.0fm)",
                                                 gps.latitude, gps.longitude, (double)gps.accuracy);
                                }
                                else
                                {
                                        snprintf(msg + offset, sizeof(msg) - offset, "\nPos: kein Fix");
                                }
                        }

                        // Status-SMS an alle hinterlegten Nummern senden
                        sms_send_to_all(msg);

                        // 6. Aufräumen, Modem ausschalten und nächsten Zustand wählen
                        led_off(LED_ALL);
                        lte_lc_power_off();

                        main_set_state(sleep);
                        break;
                }
                case transport:
                {
                        LOG_INF("Transport Case");

                        k_work_cancel_delayable(&accu_periodic_work);

                        if (hw_status.shock_ok && hw_status.shock_int_ok)
                        {
                                shock_int_enable(false);
                                shock_set_power(false);
                        }

                        if (hw_status.hall_ok && hw_status.hall_int_ok)
                        {
                                hall_int_enable(false);
                        }

                        led_off(LED_ALL);
                        led_blink(LED_GN, 1000);

                        int ret = lte_lc_connect();
                        if (ret != 0)
                        {
                                LOG_ERR("LTE-Verbindung fehlgeschlagen (%d)", ret);
                                main_set_state(error);
                                break;
                        }
                        LOG_DBG("LTE verbunden!");

                        led_off(LED_ALL);
                        led_on(LED_GN);

                        char msg[240];
                        snprintf(msg, sizeof(msg),
                                 "Das Geraet %s befindet sich nun im Transportmodus. "
                                 "Um diesen zu Verlassen betaetigen Sie den Mode-Taster fuer 2 Sekunden. "
                                 "In der zwischenzeit werden KEINE geplanten Nachrichten gesendet.",
                                 config.device_name);
                        sms_send_to_all(msg);
                        k_msleep(1000);
                        lte_lc_power_off();

                        led_off(LED_ALL);
                        led_blink(LED_RT, 1000);
                        main_set_wakeup_reason(none);
                        k_sem_reset(&system_wakeup_sem);

                        while (main_get_wakeup_reason() != button_long)
                        {
                                k_sem_take(&system_wakeup_sem, K_FOREVER);

                                if (main_get_wakeup_reason() != button_long)
                                {
                                        main_set_wakeup_reason(none);
                                }
                        }

                        led_blink(LED_GN, 1000);

                        ret = lte_lc_connect();
                        if (ret != 0)
                        {
                                LOG_ERR("LTE-Verbindung fehlgeschlagen (%d)", ret);
                                main_set_state(error);
                                break;
                        }
                        LOG_DBG("LTE verbunden!");

                        led_off(LED_GN);
                        led_on(LED_GN);
                        led_blink(LED_RT, 1000);

                        snprintf(msg, sizeof(msg),
                                 "Das Geraet %s befindet sich nun NICHT mehr im Transportmodus. Wechsle zum normalen Betrieb.",
                                 config.device_name);
                        sms_send_to_all(msg);
                        k_msleep(1000);
                        lte_lc_power_off();

                        main_set_wakeup_reason(none);
                        led_off(LED_ALL);
                        main_set_state(sleep);
                        break;
                }
                case alarm:
                {
                        if (config.alarm_enabled == false)
                        {
                                main_set_state(sleep);
                                break;
                        }
                        else
                        {

                                enum ThresholdReason reason = main_get_threshold_reason();

                                led_off(LED_ALL);
                                led_blink(LED_GN, 1000);

                                int ret = lte_lc_connect();
                                if (ret != 0)
                                {
                                        LOG_ERR("LTE-Verbindung fehlgeschlagen (%d)", ret);
                                        main_set_state(error);
                                        break;
                                }
                                LOG_DBG("LTE verbunden!");

                                led_off(LED_ALL);
                                led_on(LED_GN);

                                switch (reason)
                                {
                                case akku_thr:
                                {
                                        LOG_INF("Akku leer");

                                        char msg[240];
                                        snprintf(msg, sizeof(msg),
                                                 "WARNUNG der Akku im Geraet %s ist bei %d Prozent. "
                                                 "Bitte wechseln Sie den Akku zeitnah aus oder "
                                                 "laden Sie das Geraet auf.",
                                                 config.device_name,
                                                 akku.percent);
                                        sms_send_to_all(msg);
                                        k_msleep(1000);
                                        lte_lc_power_off();

                                        led_off(LED_ALL);

                                        akku_warnung_raus = true;
                                        k_work_cancel_delayable(&accu_periodic_work);

                                        main_set_wakeup_reason(none);
                                        main_set_state(sleep);

                                        break;
                                }

                                case hall_thr:
                                {
                                        LOG_INF("Hall Threshold");

                                        char msg[240];
                                        snprintf(msg, sizeof(msg),
                                                 "WARNUNG das Geraet %s ist NICHT mehr magnetisch befestigt. ",
                                                 config.device_name);
                                        sms_send_to_all(msg);
                                        k_msleep(1000);
                                        lte_lc_power_off();

                                        led_off(LED_ALL);

                                        main_set_wakeup_reason(none);
                                        main_set_state(sleep);
                                        break;
                                }

                                case shock_thr:
                                {
                                        LOG_WRN("shock Threshold");

                                        char msg[240];
                                        snprintf(msg, sizeof(msg),
                                                 "WARNUNG das Geraet %s hat eine Erschuetterung festgestellt ",
                                                 config.device_name);
                                        sms_send_to_all(msg);
                                        k_msleep(1000);
                                        lte_lc_power_off();

                                        led_off(LED_ALL);

                                        main_set_wakeup_reason(none);
                                        main_set_state(sleep);
                                        break;
                                }

                                case none_thr:
                                default:
                                        LOG_WRN("Unbekannter Aufwachgrund (%d) -> bleibe in sleep", reason);
                                        main_set_state(sleep);
                                        break;
                                }
                                main_set_threshold_reason(none_thr);

                                break;
                        }
                }
                case error:
                {
                        LOG_INF("Error Case");

                        led_off(LED_ALL);
                        led_blink(LED_GN, 1000);

                        int ret = lte_lc_connect();
                        if (ret != 0)
                        {
                                LOG_ERR("LTE-Verbindung fehlgeschlagen (%d)", ret);
                                main_set_state(error);
                                break;
                        }
                        LOG_DBG("LTE verbunden!");

                        led_off(LED_ALL);
                        led_on(LED_GN);

                        char msg[240];
                        snprintf(msg, sizeof(msg),
                                 "KRITISCHER FEHLER im Geraet %s!"
                                 "Eines der folgenden systemrelevanten Funktionen funktioniert nicht richtig\n"
                                 "Akkusensor: %s\n"
                                 "Speicher: %s\n"
                                 "GPS: %s\n"
                                 "SMS: %s",
                                 config.device_name,
                                 hw_status.akku_ok ? "OK" : "FEHLER",
                                 hw_status.flash_ok ? "OK" : "FEHLER",
                                 hw_status.gps_ok ? "OK" : "FEHLER",
                                 hw_status.sms_ok ? "OK" : "FEHLER");

                        LOG_ERR("KRITISCHER FEHLER im Geraet %s!"
                                "Eines der folgenden systemrelevanten Funktionen funktioniert nicht richtig\n"
                                "Akkusensor: %s\n"
                                "Speicher: %s\n"
                                "GPS: %s\n"
                                "SMS: %s",
                                config.device_name,
                                hw_status.akku_ok ? "OK" : "FEHLER",
                                hw_status.flash_ok ? "OK" : "FEHLER",
                                hw_status.gps_ok ? "OK" : "FEHLER",
                                hw_status.sms_ok ? "OK" : "FEHLER");
                        sms_send_to_all(msg);
                        k_msleep(1000);
                        lte_lc_power_off();

                        led_off(LED_ALL);

                        led_blink(LED_ALL, 100);
                        k_sem_reset(&system_wakeup_sem);
                        k_sem_take(&system_wakeup_sem, K_FOREVER);
                        break;
                }
                default:
                        break;
                }
        }
}