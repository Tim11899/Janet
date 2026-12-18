#include "main.h"
#include "gps.h"
#include "time.h"

#define TIMEOUT K_SECONDS(600)

LOG_MODULE_REGISTER(gps, LOG_LEVEL_INF);

// Binäres Semaphor zur Synchronisation zwischen Callback und get_location()
// Ein Semaphor blockiert bzw. pausiert einen Thread (k_sem_take) bis dieser durch einen anderen Thread oder ISR wieder freigegeben wirde (k_sem_give)
static K_SEM_DEFINE(gnss_fix_sem, 0, 1);

// Letzter empfangener PVT-Datensatz (Position, Velocity, Time)
static struct nrf_modem_gnss_pvt_data_frame last_pvt_data;

// GNSS Event Callback
static void gnss_event_handler(int event)
{
    switch (event)
    {

    case NRF_MODEM_GNSS_EVT_PVT:

        if (!nrf_modem_gnss_read(&last_pvt_data, sizeof(last_pvt_data), NRF_MODEM_GNSS_DATA_PVT)) // liest das aktuelle Datenpaket ein
        {
            int sv_used_count = 0;
            int sv_tracked_count = 0;

            for (int i = 0; i < NRF_MODEM_GNSS_MAX_SATELLITES; i++)
            {
                if (last_pvt_data.sv[i].sv > 0)
                {
                    sv_tracked_count++;
                    if (last_pvt_data.sv[i].flags & NRF_MODEM_GNSS_SV_FLAG_USED_IN_FIX)
                    {
                        sv_used_count++;
                    }
                }
            }

            // Prüfen, ob ein gültiger Fix vorhanden ist
            if (last_pvt_data.flags & NRF_MODEM_GNSS_PVT_FLAG_FIX_VALID)
            {
                // Wartenden Thread aufwecken
                set_time_utc(last_pvt_data.datetime.year,
                             last_pvt_data.datetime.month,
                             last_pvt_data.datetime.day,
                             last_pvt_data.datetime.hour,
                             last_pvt_data.datetime.minute,
                             last_pvt_data.datetime.seconds);
                k_sem_give(&gnss_fix_sem);
            }
            else
            {
                LOG_DBG("Satellitensuche aktiv: genutzt=%d, verfolgt=%d", sv_used_count, sv_tracked_count);
            }
        }
        break;

    case NRF_MODEM_GNSS_EVT_BLOCKED:
    {
        LOG_WRN("GNSS-Empfang durch LTE-Aktivität blockiert.");
        break;
    }
    case NRF_MODEM_GNSS_EVT_UNBLOCKED:
    {
        LOG_INF("GNSS-Empfang wieder freigegeben.");
        break;
    }
    default:
        break;
    }
}

// Initialisiert das Modem und registriert den GNSS Callback
int gps_init(void)
{
    int ret;

    // Modem Library initialisieren
    ret = nrf_modem_lib_init();

    if (ret)
    {
        LOG_ERR("Modem Library Initialisierung fehlgeschlagen: %d", ret);
        return ret;
    }

    // Systemmodus LTE-M + GNSS setzen
    ret = lte_lc_system_mode_set(LTE_LC_SYSTEM_MODE_LTEM_GPS, LTE_LC_SYSTEM_MODE_PREFER_AUTO);

    if (ret)
    {
        LOG_ERR("Systemmodus konnte nicht gesetzt werden: %d", ret);
        return ret;
    }

    // GNSS Event Handler registrieren
    ret = nrf_modem_gnss_event_handler_set(gnss_event_handler);

    if (ret)
    {
        LOG_ERR("GNSS Event Handler konnte nicht registriert werden: %d", ret);
        return ret;
    }

    LOG_INF("GPS-Modul erfolgreich initialisiert.");

    return 0;
}

// Führt eine Positionsbestimmung durch 10 Minuten Timeout sollte passen
int get_location(struct gps_data *data)
{
    k_timeout_t timeout = TIMEOUT;
    int ret;

    if (data == NULL)
    {
        return -EINVAL;
    }

    // Zielstruktur leeren
    memset(data, 0, sizeof(struct gps_data));

    // Semaphor zurücksetzen
    k_sem_reset(&gnss_fix_sem);

    // GNSS-Funktionalität im Modem aktivieren
    ret = lte_lc_func_mode_set(LTE_LC_FUNC_MODE_ACTIVATE_GNSS);

    if (ret)
    {
        LOG_ERR("GNSS-Funktionsmodus konnte nicht aktiviert werden: %d", ret);
        return ret;
    }

    // Satellitensuche starten
    ret = nrf_modem_gnss_start(); // Ruft automatisch im Hintergrund die Handler funktion auf.

    if (ret)
    {
        LOG_ERR("Fehler beim Starten von GNSS: %d", ret);

        // GNSS-Funktionalität wieder deaktivieren
        lte_lc_func_mode_set(LTE_LC_FUNC_MODE_DEACTIVATE_GNSS);

        return ret;
    }

    LOG_INF("Suche nach GPS-Fix gestartet...");

    // Auf gültigen GPS-Fix warten oder auf Timeout
    ret = k_sem_take(&gnss_fix_sem, timeout); // Pausiert die Funktion solange bis der Handler zurückmeldet Fix gefunden oder Timeout

    // GNSS-Empfänger stoppen
    int stop_err = nrf_modem_gnss_stop();

    if (stop_err)
    {
        LOG_WRN("GNSS konnte nicht sauber gestoppt werden: %d", stop_err);
    }

    // GNSS-Funktionalität deaktivieren
    int mode_err = lte_lc_func_mode_set(LTE_LC_FUNC_MODE_DEACTIVATE_GNSS);

    if (mode_err)
    {
        LOG_WRN("GNSS-Funktionsmodus konnte nicht deaktiviert werden: %d", mode_err);
    }

    // Ergebnis der Wartezeit auswerten
    if (ret == -EAGAIN)
    {
        LOG_WRN("Timeout: Kein GPS-Fix innerhalb der vorgegebenen Zeit.");
        data->latitude = 0.0;
        data->longitude = 0.0;
        data->accuracy = INFINITY;
        data->has_fix = false;
        return -EAGAIN;
    }
    else if (ret != 0)
    {
        LOG_ERR("Fehler beim Warten auf GNSS-Semaphor: %d", ret);
        return ret;
    }

    // Positionsdaten übernehmen
    data->latitude = last_pvt_data.latitude;
    data->longitude = last_pvt_data.longitude;
    data->accuracy = last_pvt_data.accuracy;
    data->has_fix = true;

    LOG_INF("Positionsdaten erfolgreich übernommen.");

    return 0;
}
