#include "main.h"
#include "time.h"

LOG_MODULE_REGISTER(app_time, LOG_LEVEL_INF);

// Globale Synchronisationswerte
static int64_t sync_uptime_ms = 0;
static int64_t sync_unix_sec = 0;
static bool time_is_synchronized = false;

// Hilfsfunktion: Wochentag berechnen (0 = Sonntag, 1 = Montag, ..., 6 = Samstag)
static int get_day_of_week(int year, int month, int day)
{
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 3)
    {
        year -= 1;
    }
    return (year + year / 4 - year / 100 + year / 400 + t[month - 1] + day) % 7;
}

// Prüft, ob ein gegebenes Datum in UTC in die mitteleuropäische Sommerzeit (MESZ) fällt.
// Sommerzeit (MESZ): Letzter Sonntag im März ab 01:00 UTC bis letzter Sonntag im Oktober 01:00 UTC.
static bool is_dst_eu(uint16_t year, uint8_t month, uint8_t day, uint8_t hour_utc)
{
    if (month < 3 || month > 10)
    {
        return false;
    }
    if (month > 3 && month < 10)
    {
        return true;
    }

    // März oder Oktober: Datum des letzten Sonntags ermitteln
    int last_sunday = 31 - get_day_of_week(year, month, 31);

    if (month == 3)
    {
        if (day > last_sunday)
            return true;
        if (day < last_sunday)
            return false;
        return hour_utc >= 1; // Am letzten Sonntag im März schaltet UTC 01:00 um
    }
    else
    { // Monat 10 (Oktober)
        if (day < last_sunday)
            return true;
        if (day > last_sunday)
            return false;
        return hour_utc < 1; // Am letzten Sonntag im Oktober endet MESZ um 01:00 UTC
    }
}

// Konvertiert Datum/Uhrzeit in Unix-Timestamp (Sekunden seit 01.01.1970 00:00:00 UTC)
static int64_t date_to_unix(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
{
    int y = year - 1970;
    int leap_years = (year - 1 - 1968) / 4 - (year - 1 - 1900) / 100 + (year - 1 - 1600) / 400;

    static const int days_in_months[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int days_this_year = 0;
    for (int i = 0; i < month - 1; i++)
    {
        days_this_year += days_in_months[i];
    }
    // Schaltjahr prüfen
    if (month > 2 && ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)))
    {
        days_this_year += 1;
    }

    int64_t total_days = (int64_t)y * 365 + leap_years + days_this_year + (day - 1);
    return total_days * 86400 + (int64_t)hour * 3600 + (int64_t)minute * 60 + second;
}

// Hilfsfunktion: Anzahl Tage vor Jahresbeginn seit 1970
static int64_t days_before_year(int y)
{
    int y1 = y - 1970;
    int leaps = (y - 1 - 1968) / 4 - (y - 1 - 1900) / 100 + (y - 1 - 1600) / 400;
    return (int64_t)y1 * 365 + leaps;
}

// Konvertiert Unix-Timestamp zurück in Datum und Uhrzeit (UTC)
static void unix_to_date(int64_t ts, uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *hour, uint8_t *minute, uint8_t *second)
{
    int64_t seconds_in_day = ts % 86400;
    if (seconds_in_day < 0)
        seconds_in_day += 86400;

    *hour = (uint8_t)(seconds_in_day / 3600);
    *minute = (uint8_t)((seconds_in_day % 3600) / 60);
    *second = (uint8_t)(seconds_in_day % 60);

    int64_t days = ts / 86400;

    int y = 1970 + (int)(days / 365);
    while (days_before_year(y + 1) <= days)
    {
        y++;
    }
    while (days_before_year(y) > days)
    {
        y--;
    }
    *year = (uint16_t)y;

    int day_of_year = (int)(days - days_before_year(y));
    uint8_t days_in_months[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))
    {
        days_in_months[1] = 29;
    }

    uint8_t m = 0;
    while (m < 12 && day_of_year >= days_in_months[m])
    {
        day_of_year -= days_in_months[m];
        m++;
    }
    *month = m + 1;
    *day = (uint8_t)(day_of_year + 1);
}

void time_init(void)
{
    sync_uptime_ms = 0;
    sync_unix_sec = 0;
    time_is_synchronized = false;
    LOG_DBG("Zeitmodul initialisiert (Wartet auf Synchronisation via GNSS/LTE).");
}

void set_time_unix(int64_t unix_timestamp_sec)
{
    sync_unix_sec = unix_timestamp_sec;
    sync_uptime_ms = k_uptime_get();
    time_is_synchronized = true;

    LOG_DBG("Uhrzeit erfolgreich synchronisiert (Unix TS: %lld)", unix_timestamp_sec);
}

void set_time_utc(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second)
{
    int64_t ts = date_to_unix(year, month, day, hour, minute, second);
    set_time_unix(ts);
}

int get_current_time(struct time_data *time_out)
{
    if (time_out == NULL)
    {
        return -EINVAL;
    }

    if (!time_is_synchronized)
    {
        time_out->is_valid = false;
        return -EAGAIN;
    }

    int64_t elapsed_ms = k_uptime_get() - sync_uptime_ms;
    int64_t current_utc_sec = sync_unix_sec + (elapsed_ms / 1000);

    // 1. Datum und Uhrzeit in UTC bestimmen
    uint16_t y;
    uint8_t m, d, h_utc, min, sec;
    unix_to_date(current_utc_sec, &y, &m, &d, &h_utc, &min, &sec);

    time_out->year = y;
    time_out->month = m;
    time_out->day = d;
    time_out->utc_hour = h_utc;
    time_out->minute = min;
    time_out->second = sec;

    // 2. Sommerzeit/Winterzeit für Deutschland (MEZ/MESZ) prüfen
    bool dst = is_dst_eu(y, m, d, h_utc);
    time_out->is_dst = dst;

    // Offsets: Winterzeit (MEZ) = UTC + 1h, Sommerzeit (MESZ) = UTC + 2h
    int offset_hours = dst ? 2 : 1;

    // Umwandlung von UTC auf Lokalzeit (unter Berücksichtigung von Tages-/Monats-Überlauf)
    int64_t local_sec = current_utc_sec + ((int64_t)offset_hours * 3600);
    uint16_t ly;
    uint8_t lm, ld, lh, lmin, lsec;
    unix_to_date(local_sec, &ly, &lm, &ld, &lh, &lmin, &lsec);

    time_out->year = ly;
    time_out->month = lm;
    time_out->day = ld;
    time_out->hour = lh;
    time_out->is_valid = true;

    return 0;
}

// wird evtl deaktiviert weil nicht benötigt
void print_current_time(void)
{
    struct time_data now;
    if (get_current_time(&now) == 0)
    {
        LOG_DBG("Aktülle Uhrzeit (%s): %02d.%02d.%04d %02d:%02d:%02d (UTC: %02d:%02d)",
                now.is_dst ? "MESZ/Sommerzeit" : "MEZ/Winterzeit",
                now.day, now.month, now.year,
                now.hour, now.minute, now.second,
                now.utc_hour, now.minute);
    }
    else
    {
        LOG_WRN("Uhrzeit noch nicht synchronisiert!");
    }
}

// dynamische Wartezeit zum aufwachen berechnen
int64_t calc_2_next_schedule(const struct schedule_config *sched)
{
    if (sched == NULL || sched->count == 0)
    {
        return -1;
    }

    struct time_data now;
    if (get_current_time(&now) != 0)
    {
        LOG_WRN("calc_2_next_schedule: Uhrzeit noch nicht synchronisiert.");
        return -1;
    }

    int32_t now_sec = ((int32_t)now.hour * 3600) + ((int32_t)now.minute * 60) + (int32_t)now.second;
    int32_t min_diff_sec = -1;

    uint8_t limit = sched->count;
    if (limit > MAX_SCHEDULE_ENTRIES)
    {
        limit = MAX_SCHEDULE_ENTRIES;
    }

    for (uint8_t i = 0; i < limit; i++)
    {
        uint8_t h = sched->entries[i].hour;
        uint8_t m = sched->entries[i].minute;

        // Ungültige / deaktivierte Slots (z. B. hour == 255) überspringen 
        if (h > 23 || m > 59)
        {
            continue;
        }

        int32_t target_sec = ((int32_t)h * 3600) + ((int32_t)m * 60);
        int32_t diff = target_sec - now_sec;

        // Liegt der Termin heute schon in der Vergangenheit, gilt er für morgen 
        if (diff <= 0)
        {
            diff += 86400;
        }

        if (min_diff_sec < 0 || diff < min_diff_sec)
        {
            min_diff_sec = diff;
        }
    }

    return (int64_t)min_diff_sec;
}