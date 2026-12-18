#include "main.h"
#include "sms.h"
#include "flash.h"
#include "shock.h"
#include "hall.h"
#include <ctype.h>
#include <stdlib.h>

LOG_MODULE_REGISTER(app_sms, LOG_LEVEL_INF);

#define SMS_RX_BUF_SIZE 256
#define SMS_RESP_BUF_SIZE 512

static int sms_handle = -1;
static struct device_config *active_cfg = NULL;

/* Merkt sich den per SET ATTACHED gesetzten Zustand (-1 = Standard/wie MAGNET) */
static int8_t attached_override = -1;

/* Puffer fuer asynchrone Verarbeitung in der System-Workqueue */
static struct k_work sms_rx_work;
static char rx_sender[PHONE_NUM_MAX_LEN];
static char rx_payload[SMS_RX_BUF_SIZE];
static bool rx_busy = false;

/* Ausstehende Aktion fuer die State Machine in main.c */
static enum sms_action pending_action = SMS_ACT_NONE;
static char pending_sender[PHONE_NUM_MAX_LEN];

/* =========================================================================
 * Hilfsfunktionen fuer String-Bereinigung, Telefonnummern und Vergleich
 * ========================================================================= */
static char *trim_whitespace(char *str)
{
    while (*str && isspace((unsigned char)*str))
    {
        str++;
    }
    if (*str == '\0')
    {
        return str;
    }
    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end))
    {
        *end = '\0';
        end--;
    }
    return str;
}

static bool equals_ignore_case(const char *a, const char *b)
{
    while (*a && *b)
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
        {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static bool starts_with_ignore_case(const char *str, const char *prefix)
{
    while (*prefix)
    {
        if (*str == '\0' || tolower((unsigned char)*str) != tolower((unsigned char)*prefix))
        {
            return false;
        }
        str++;
        prefix++;
    }
    return true;
}

static bool parse_bool_val(const char *val, bool *out)
{
    if (equals_ignore_case(val, "ON") || equals_ignore_case(val, "1") || equals_ignore_case(val, "TRUE"))
    {
        *out = true;
        return true;
    }
    if (equals_ignore_case(val, "OFF") || equals_ignore_case(val, "0") || equals_ignore_case(val, "FALSE"))
    {
        *out = false;
        return true;
    }
    return false;
}

/* Bereinigt eine eingegebene Telefonnummer:
 * - Entfernt Leerzeichen, Bindestriche, Klammern und Schraegstriche
 * - Behaelt ein fuehrendes '+' bei
 * - Wandelt fuehrendes '00' in '+' um (z. B. 0049... -> +49...)
 */
static void sanitize_phone_number(const char *src, char *dst, size_t dst_size)
{
    if (dst_size == 0)
    {
        return;
    }

    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j < dst_size - 1; i++)
    {
        unsigned char c = (unsigned char)src[i];
        if (c == '+' && j == 0)
        {
            dst[j++] = '+';
        }
        else if (isdigit(c))
        {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';

    /* 00... am Anfang in +... umwandeln */
    if (dst[0] == '0' && dst[1] == '0')
    {
        dst[0] = '+';
        memmove(&dst[1], &dst[2], strlen(&dst[2]) + 1);
    }
}

/* Extrahiert reine Ziffern ohne fuehrende '00' oder einzelne '0' fuer den Vergleich */
static void normalize_phone_digits(const char *in, char *out, size_t out_size)
{
    size_t j = 0;
    for (size_t i = 0; in[i] != '\0' && j < out_size - 1; i++)
    {
        if (isdigit((unsigned char)in[i]))
        {
            out[j++] = in[i];
        }
    }
    out[j] = '\0';

    if (out[0] == '0' && out[1] == '0')
    {
        memmove(out, out + 2, strlen(out + 2) + 1);
    }
    else if (out[0] == '0')
    {
        memmove(out, out + 1, strlen(out + 1) + 1);
    }
}

/* Vergleicht zwei Telefonnummern tolerant (mit/ohne '+', '00' oder fuehrende '0') */
static bool phone_numbers_match(const char *a, const char *b)
{
    char da[PHONE_NUM_MAX_LEN];
    char db[PHONE_NUM_MAX_LEN];

    normalize_phone_digits(a, da, sizeof(da));
    normalize_phone_digits(b, db, sizeof(db));

    size_t la = strlen(da);
    size_t lb = strlen(db);
    if (la == 0 || lb == 0)
    {
        return false;
    }

    if (strcmp(da, db) == 0)
    {
        return true;
    }

    /* Falls eine Nummer Landesvorwahl enthaelt (z. B. 49170...) und die andere nur 170... */
    if (la > lb && lb >= 7 && strcmp(da + (la - lb), db) == 0)
    {
        return true;
    }
    if (lb > la && la >= 7 && strcmp(db + (lb - la), da) == 0)
    {
        return true;
    }

    return false;
}

/* Prueft, ob der Absender berechtigt ist.
 * Wenn noch keine Nummer gespeichert ist (z. B. beim ersten Start), darf jeder konfigurieren.
 */
static bool is_sender_authorized(const char *sender)
{
    if (active_cfg == NULL)
    {
        return true;
    }

    bool any_number_set = false;
    for (int i = 0; i < MAX_PHONE_NUMBERS; i++)
    {
        if (active_cfg->phone_numbers[i][0] != '\0')
        {
            any_number_set = true;
            if (phone_numbers_match(active_cfg->phone_numbers[i], sender))
            {
                return true;
            }
        }
    }

    return !any_number_set;
}

/* =========================================================================
 * Parser fuer einzelne Befehlszeilen
 * ========================================================================= */
static void handle_single_command(char *line, const char *sender, char *resp, size_t resp_size,
                                  bool *cfg_changed, bool *wake_main)
{
    char *cmd = trim_whitespace(line);
    if (*cmd == '\0')
    {
        return;
    }

    /* --- Steuer- und Abfragebefehle (ohne '=') --- */
    if (equals_ignore_case(cmd, "GET CONFIG"))
    {
        if (active_cfg == NULL)
        {
            strncat(resp, "ERR: NO CFG\n", resp_size - strlen(resp) - 1);
            return;
        }

        const char *attached_str = (attached_override == 1)   ? "ON"
                                   : (attached_override == 0) ? "OFF"
                                                              : (active_cfg->hall_enabled ? "ON(auto)" : "OFF(auto)");

        char buf[260];
        snprintf(buf, sizeof(buf),
                 "NAME=%s\n"
                 "TEL1=%s\n"
                 "TEL2=%s\n"
                 "TEL3=%s\n"
                 "ALARM=%s\n"
                 "TEMP=%s\n"
                 "MAGNET=%s\n"
                 "ATTACHED=%s\n"
                 "SLOPE=%s\n"
                 "SHOCK=%s\n"
                 "SHOCK_SENS=%u\n",
                 active_cfg->device_name[0] ? active_cfg->device_name : "-",
                 active_cfg->phone_numbers[0][0] ? active_cfg->phone_numbers[0] : "-",
                 active_cfg->phone_numbers[1][0] ? active_cfg->phone_numbers[1] : "-",
                 active_cfg->phone_numbers[2][0] ? active_cfg->phone_numbers[2] : "-",
                 active_cfg->alarm_enabled ? "ON" : "OFF",
                 active_cfg->temp_enabled ? "ON" : "OFF",
                 active_cfg->hall_enabled ? "ON" : "OFF",
                 attached_str,
                 active_cfg->slope_enabled ? "ON" : "OFF",
                 active_cfg->shock_enabled ? "ON" : "OFF",
                 active_cfg->shock_sensitivity);
        strncat(resp, buf, resp_size - strlen(resp) - 1);

        /* Alle 10 SLEEP-Slots mit Status (HH:MM oder OFF) ausgeben */
        for (int i = 0; i < MAX_SCHEDULE_ENTRIES; i++)
        {
            char tbuf[24];
            if (i < active_cfg->schedule.count && active_cfg->schedule.entries[i].hour <= 23)
            {
                snprintf(tbuf, sizeof(tbuf), "SLEEP%d=%02u:%02u\n",
                         i + 1,
                         active_cfg->schedule.entries[i].hour,
                         active_cfg->schedule.entries[i].minute);
            }
            else
            {
                snprintf(tbuf, sizeof(tbuf), "SLEEP%d=OFF\n", i + 1);
            }
            strncat(resp, tbuf, resp_size - strlen(resp) - 1);
        }
        return;
    }

    if (equals_ignore_case(cmd, "START"))
    {
        pending_action = SMS_ACT_START;
        strncpy(pending_sender, sender, PHONE_NUM_MAX_LEN - 1);
        pending_sender[PHONE_NUM_MAX_LEN - 1] = '\0';
        strncat(resp, "OK: START\n", resp_size - strlen(resp) - 1);
        *wake_main = true;
        return;
    }

    if (equals_ignore_case(cmd, "REBOOT"))
    {
        pending_action = SMS_ACT_REBOOT;
        strncpy(pending_sender, sender, PHONE_NUM_MAX_LEN - 1);
        pending_sender[PHONE_NUM_MAX_LEN - 1] = '\0';
        strncat(resp, "OK: REBOOT\n", resp_size - strlen(resp) - 1);
        *wake_main = true;
        return;
    }

    if (equals_ignore_case(cmd, "RESET_CFG"))
    {
        if (active_cfg != NULL)
        {
            config_set_default(active_cfg);
            attached_override = -1;
            *cfg_changed = true;
            strncat(resp, "OK: RESET_CFG\n", resp_size - strlen(resp) - 1);
        }
        return;
    }

    /* --- SET-Befehle (Format: SET <KEY> = <VALUE>) --- */
    if (!starts_with_ignore_case(cmd, "SET "))
    {
        strncat(resp, "ERR: UNKNOWN CMD\n", resp_size - strlen(resp) - 1);
        return;
    }

    if (active_cfg == NULL)
    {
        strncat(resp, "ERR: NO CFG\n", resp_size - strlen(resp) - 1);
        return;
    }

    char *eq = strchr(cmd + 4, '=');
    if (eq == NULL)
    {
        strncat(resp, "ERR: MISSING =\n", resp_size - strlen(resp) - 1);
        return;
    }

    *eq = '\0';
    char *key = trim_whitespace(cmd + 4);
    char *val = trim_whitespace(eq + 1);

    if (equals_ignore_case(key, "NAME"))
    {
        strncpy(active_cfg->device_name, val, DEVICE_NAME_MAX_LEN - 1);
        active_cfg->device_name[DEVICE_NAME_MAX_LEN - 1] = '\0';
        *cfg_changed = true;
        strncat(resp, "OK: NAME\n", resp_size - strlen(resp) - 1);
    }
    else if (equals_ignore_case(key, "TEL1") || equals_ignore_case(key, "TEL2") || equals_ignore_case(key, "TEL3"))
    {
        int idx = key[3] - '1'; /* 0, 1 oder 2 */
        if (equals_ignore_case(val, "OFF") || equals_ignore_case(val, "-"))
        {
            active_cfg->phone_numbers[idx][0] = '\0';
            *cfg_changed = true;
            strncat(resp, "OK: TEL OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            char clean_num[PHONE_NUM_MAX_LEN];
            sanitize_phone_number(val, clean_num, sizeof(clean_num));
            if (strlen(clean_num) < 4)
            {
                strncat(resp, "ERR: TEL\n", resp_size - strlen(resp) - 1);
                return;
            }
            strncpy(active_cfg->phone_numbers[idx], clean_num, PHONE_NUM_MAX_LEN - 1);
            active_cfg->phone_numbers[idx][PHONE_NUM_MAX_LEN - 1] = '\0';
            *cfg_changed = true;
            strncat(resp, "OK: TEL\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (equals_ignore_case(key, "ALARM"))
    {
        bool on;
        if (parse_bool_val(val, &on))
        {
            active_cfg->alarm_enabled = on;
            *cfg_changed = true;
            strncat(resp, on ? "OK: ALARM=ON\n" : "OK: ALARM=OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: ALARM\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (starts_with_ignore_case(key, "SLEEP") && isdigit((unsigned char)key[5]))
    {
        int slot = atoi(key + 5) - 1; /* SLEEP1 -> Index 0 */
        if (slot < 0 || slot >= MAX_SCHEDULE_ENTRIES)
        {
            strncat(resp, "ERR: SLEEP SLOT\n", resp_size - strlen(resp) - 1);
            return;
        }

        if (equals_ignore_case(val, "OFF"))
        {
            /* Ungueltige Stunde 255 markiert Slot als deaktiviert */
            active_cfg->schedule.entries[slot].hour = 255;
            active_cfg->schedule.entries[slot].minute = 0;
            *cfg_changed = true;
            strncat(resp, "OK: SLEEP OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            int hh = -1, mm = -1;
            if (sscanf(val, "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh <= 23 && mm >= 0 && mm <= 59)
            {
                /* Neue Slots bis zum aktuellen Index sauber mit 255 vorinitialisieren */
                while (active_cfg->schedule.count <= slot)
                {
                    active_cfg->schedule.entries[active_cfg->schedule.count].hour = 255;
                    active_cfg->schedule.entries[active_cfg->schedule.count].minute = 0;
                    active_cfg->schedule.count++;
                }
                active_cfg->schedule.entries[slot].hour = (uint8_t)hh;
                active_cfg->schedule.entries[slot].minute = (uint8_t)mm;
                *cfg_changed = true;
                strncat(resp, "OK: SLEEP\n", resp_size - strlen(resp) - 1);
            }
            else
            {
                strncat(resp, "ERR: TIME HH:MM\n", resp_size - strlen(resp) - 1);
            }
        }
    }
    else if (equals_ignore_case(key, "TEMP"))
    {
        bool on;
        if (parse_bool_val(val, &on))
        {
            active_cfg->temp_enabled = on;
            *cfg_changed = true;
            strncat(resp, on ? "OK: TEMP=ON\n" : "OK: TEMP=OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: TEMP\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (equals_ignore_case(key, "MAGNET"))
    {
        bool on;
        if (parse_bool_val(val, &on))
        {
            active_cfg->hall_enabled = on;
            *cfg_changed = true;
            strncat(resp, on ? "OK: MAGNET=ON\n" : "OK: MAGNET=OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: MAGNET\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (equals_ignore_case(key, "ATTACHED"))
    {
        bool on;
        if (parse_bool_val(val, &on))
        {
            hall_int_enable(on);
            attached_override = on ? 1 : 0;
            strncat(resp, on ? "OK: ATTACHED=ON\n" : "OK: ATTACHED=OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: ATTACHED\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (equals_ignore_case(key, "SLOPE"))
    {
        bool on;
        if (parse_bool_val(val, &on))
        {
            active_cfg->slope_enabled = on;
            shock_set_power(active_cfg->shock_enabled || active_cfg->slope_enabled);
            *cfg_changed = true;
            strncat(resp, on ? "OK: SLOPE=ON\n" : "OK: SLOPE=OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: SLOPE\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (equals_ignore_case(key, "SHOCK"))
    {
        bool on;
        if (parse_bool_val(val, &on))
        {
            active_cfg->shock_enabled = on;
            shock_set_power(active_cfg->shock_enabled || active_cfg->slope_enabled);
            shock_int_enable(on);
            *cfg_changed = true;
            strncat(resp, on ? "OK: SHOCK=ON\n" : "OK: SHOCK=OFF\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: SHOCK\n", resp_size - strlen(resp) - 1);
        }
    }
    else if (equals_ignore_case(key, "SHOCK_SENS"))
    {
        int lvl = atoi(val);
        if (lvl >= 1 && lvl <= 3)
        {
            active_cfg->shock_sensitivity = (uint8_t)lvl;
            shock_set_sensitivity((uint8_t)lvl);
            *cfg_changed = true;
            strncat(resp, "OK: SHOCK_SENS\n", resp_size - strlen(resp) - 1);
        }
        else
        {
            strncat(resp, "ERR: SENS 1..3\n", resp_size - strlen(resp) - 1);
        }
    }
    else
    {
        strncat(resp, "ERR: UNKNOWN KEY\n", resp_size - strlen(resp) - 1);
    }
}

/* =========================================================================
 * Workqueue-Handler zur sicheren Befehlsausfuehrung ausserhalb des Callbacks
 * ========================================================================= */
static void sms_rx_work_handler(struct k_work *work)
{
    ARG_UNUSED(work);

    if (!is_sender_authorized(rx_sender))
    {
        LOG_WRN("Unautorisierte SMS von %s ignoriert.", rx_sender);
        rx_busy = false;
        return;
    }

    char resp[SMS_RESP_BUF_SIZE];
    resp[0] = '\0';
    bool cfg_changed = false;
    bool wake_main = false;

    /* Mehrere Befehle pro SMS (durch Zeilenumbruch getrennt) unterstuetzen */
    char *saveptr = NULL;
    char *line = strtok_r(rx_payload, "\r\n", &saveptr);
    while (line != NULL)
    {
        handle_single_command(line, rx_sender, resp, sizeof(resp), &cfg_changed, &wake_main);
        line = strtok_r(NULL, "\r\n", &saveptr);
    }

    if (cfg_changed && active_cfg != NULL)
    {
        save_config(active_cfg);
    }

    if (resp[0] != '\0')
    {
        sms_send_message(rx_sender, resp);
    }

    rx_busy = false;

    /* Erst nach dem Speichern und Senden der Antwort-SMS main() aufwecken,
     * damit ein direktes lte_lc_power_off() oder sys_reboot() die Antwort nicht abschneidet. */
    if (wake_main)
    {
        trigger_system_wakeup();
    }
}

/* =========================================================================
 * SMS-Empfangs-Callback (Modem-Thread)
 * ========================================================================= */
static void sms_callback(struct sms_data *const data, void *context)
{
    ARG_UNUSED(context);

    if (data == NULL)
    {
        return;
    }

    if (data->type == SMS_TYPE_DELIVER)
    {
        struct sms_deliver_header *header = &data->header.deliver;

        LOG_INF("Neue SMS von %s: %s", header->originating_address.address_str, data->payload);

        if (rx_busy)
        {
            LOG_WRN("SMS-Verarbeitung noch aktiv, neue Nachricht verworfen.");
            return;
        }

        rx_busy = true;
        strncpy(rx_sender, header->originating_address.address_str, PHONE_NUM_MAX_LEN - 1);
        rx_sender[PHONE_NUM_MAX_LEN - 1] = '\0';

        strncpy(rx_payload, data->payload, SMS_RX_BUF_SIZE - 1);
        rx_payload[SMS_RX_BUF_SIZE - 1] = '\0';

        k_work_submit(&sms_rx_work);
    }
    else if (data->type == SMS_TYPE_STATUS_REPORT)
    {
        LOG_INF("SMS-Statusbericht empfangen.");
    }
}

/* =========================================================================
 * Oeffentliche API
 * ========================================================================= */
int sms_module_init(void)
{
    if (sms_handle >= 0)
    {
        LOG_WRN("SMS-Listener ist bereits registriert (Handle: %d).", sms_handle);
        return 0;
    }

    k_work_init(&sms_rx_work, sms_rx_work_handler);

    sms_handle = sms_register_listener(sms_callback, NULL);
    if (sms_handle < 0)
    {
        LOG_ERR("Fehler beim Registrieren des SMS-Listeners (%d).", sms_handle);
        return sms_handle;
    }

    LOG_INF("SMS-Modul erfolgreich initialisiert (Handle: %d).", sms_handle);
    return 0;
}

void sms_set_config_ptr(struct device_config *cfg)
{
    active_cfg = cfg;
}

int sms_send_message(const char *phone_number, const char *text)
{
    if (phone_number == NULL || text == NULL)
    {
        return -EINVAL;
    }

    if (strlen(phone_number) == 0 || strlen(text) == 0)
    {
        return -EINVAL;
    }

    LOG_INF("Sende SMS an %s ...", phone_number);

    int ret = sms_send_text(phone_number, text);
    if (ret != 0)
    {
        LOG_ERR("SMS-Versand fehlgeschlagen (%d).", ret);
        return ret;
    }

    LOG_INF("SMS erfolgreich an %s gesendet.", phone_number);
    return 0;
}

int sms_send_to_all(const char *text)
{
    if (active_cfg == NULL || text == NULL)
    {
        return -EINVAL;
    }

    int sent = 0;
    for (int i = 0; i < MAX_PHONE_NUMBERS; i++)
    {
        if (active_cfg->phone_numbers[i][0] != '\0')
        {
            if (sms_send_message(active_cfg->phone_numbers[i], text) == 0)
            {
                sent++;
            }
        }
    }

    return (sent > 0) ? 0 : -ENOENT;
}

enum sms_action sms_get_pending_action(char *reply_number, size_t max_len)
{
    enum sms_action act = pending_action;
    if (act != SMS_ACT_NONE)
    {
        if (reply_number != NULL && max_len > 0)
        {
            strncpy(reply_number, pending_sender, max_len - 1);
            reply_number[max_len - 1] = '\0';
        }
        pending_action = SMS_ACT_NONE;
        pending_sender[0] = '\0';
    }
    return act;
}

void sms_module_deinit(void)
{
    if (sms_handle >= 0)
    {
        sms_unregister_listener(sms_handle);
        sms_handle = -1;
        LOG_INF("SMS-Listener abgemeldet.");
    }
}