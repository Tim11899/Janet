#include "main.h"
#include "flash.h"

LOG_MODULE_REGISTER(flash_cfg, LOG_LEVEL_INF);

#define NVS_PARTITION storage_partition
#define NVS_PARTITION_DEVICE PARTITION_DEVICE(NVS_PARTITION)
#define NVS_PARTITION_OFFSET PARTITION_OFFSET(NVS_PARTITION)

#define DEVICE_CONFIG_ID 1
#define CONFIG_MAGIC 0x4A414E45U // "JANE" - gültige Konfigurationskennung

static struct nvs_fs fs;

int flash_init(void)
{
    int ret;
    struct flash_pages_info info;

    fs.flash_device = NVS_PARTITION_DEVICE;
    if (!device_is_ready(fs.flash_device))
    {
        LOG_ERR("Flash Hardware nicht gefunden");
        return -ENODEV;
    }

    fs.offset = NVS_PARTITION_OFFSET;
    ret = flash_get_page_info_by_offs(fs.flash_device, fs.offset, &info);
    if (ret)
    {
        LOG_ERR("Page Info konnte nicht gelesen werden (%d)", ret);
        return ret;
    }

    fs.sector_size = info.size;
    fs.sector_count = 3;

    ret = nvs_mount(&fs);
    if (ret)
    {
        LOG_ERR("NVS Mount fehlgeschlagen (%d)", ret);
        return ret;
    }

    LOG_DBG("NVS Speicher erfolgreich eingebunden.");
    return 0;
}

void config_set_default(struct device_config *cfg)
{
    if (cfg == NULL)
    {
        return;
    }

    memset(cfg, 0, sizeof(struct device_config));
    cfg->magic = CONFIG_MAGIC;

    strncpy(cfg->device_name, "Janet01", DEVICE_NAME_MAX_LEN - 1);

    // Telefonnummern bleiben standardmäßig leer
    for (int i = 0; i < MAX_PHONE_NUMBERS; i++)
    {
        cfg->phone_numbers[i][0] = '\0';
    }

    cfg->alarm_enabled = true;

    // Standard-Zeitplan: 12:00
    cfg->schedule.count = 1;
    cfg->schedule.entries[0].hour = 12;
    cfg->schedule.entries[0].minute = 0;

    // Sensoren standardmässig aktiviert
    cfg->shock_enabled = true;
    cfg->slope_enabled = true;
    cfg->hall_enabled = true;
    cfg->temp_enabled = true;

    // Standard-Schwellwerte
    cfg->shock_sensitivity = 2; // 1 = niedrig, 2 = mittel, 3 = hoch
    cfg->accu_threshold = 10;
}

int save_config(const struct device_config *cfg)
{
    if (cfg == NULL)
    {
        return -EINVAL;
    }

    // Lokale Kopie mit gültigem Magic-Wert anlegen
    struct device_config copy = *cfg;
    copy.magic = CONFIG_MAGIC;

    int ret = nvs_write(&fs, DEVICE_CONFIG_ID, &copy, sizeof(copy));
    if (ret < 0)
    {
        LOG_ERR("Fehler beim Speichern der Konfiguration (%d)", ret);
        return ret;
    }

    LOG_DBG("Konfiguration erfolgreich im NVS-Flash gespeichert.");
    return 0;
}

int load_config(struct device_config *cfg)
{
    if (cfg == NULL)
    {
        return -EINVAL;
    }

    int ret = nvs_read(&fs, DEVICE_CONFIG_ID, cfg, sizeof(struct device_config));
    if (ret != sizeof(struct device_config) || cfg->magic != CONFIG_MAGIC)
    {
        LOG_WRN("Keine gültige Konfiguration im Flash -> lade Werkseinstellungen.");
        config_set_default(cfg);
        return save_config(cfg);
    }

    LOG_DBG("Konfiguration erfolgreich aus NVS-Flash geladen.");
    return 0;
}

// Wird warscheinlich noch deaktiviert. braucht man später nicht
void print_config(const struct device_config *cfg)
{
    if (cfg == NULL)
    {
        return;
    }

    LOG_INF("========== GERÄTE-KONFIGURATION ==========");
    LOG_INF("Name         : %s", cfg->device_name);

    for (int i = 0; i < MAX_PHONE_NUMBERS; i++)
    {
        if (cfg->phone_numbers[i][0] != '\0')
        {
            LOG_INF("Telefon %d    : %s", i + 1, cfg->phone_numbers[i]);
        }
        else
        {
            LOG_INF("Telefon %d    : (nicht gesetzt)", i + 1);
        }
    }

    LOG_INF("Alarmmodus   : %s",
            cfg->alarm_enabled ? "AN" : "AUS");
    LOG_INF("Sensoren     : Shock=%s, Slope=%s, Hall=%s, Temp=%s",
            cfg->shock_enabled ? "AN" : "AUS",
            cfg->slope_enabled ? "AN" : "AUS",
            cfg->hall_enabled ? "AN" : "AUS",
            cfg->temp_enabled ? "AN" : "AUS");
    LOG_INF("Schwellwerte : Shock-Sens=%u, Akku=%d", cfg->shock_sensitivity, cfg->accu_threshold);
    // Hier auch noch Akkuschwelle
    LOG_INF("Zeitplan (%u Einträge):", cfg->schedule.count);
    for (int i = 0; i < cfg->schedule.count && i < MAX_SCHEDULE_ENTRIES; i++)
    {
        LOG_INF("  [%d] %02u:%02u Uhr",
                i + 1, cfg->schedule.entries[i].hour, cfg->schedule.entries[i].minute);
    }
    LOG_INF("===========================================");
}

int reset_config(void)
{
    struct device_config defaults;
    config_set_default(&defaults);
    LOG_WRN("Konfiguration wird auf Werkseinstellungen zurückgesetzt...");
    return save_config(&defaults);
}
