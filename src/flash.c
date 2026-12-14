#include "main.h"
#include "flash.h"

LOG_MODULE_REGISTER(flash_gps, LOG_LEVEL_INF);

#define NVS_PARTITION storage_partition
#define NVS_PARTITION_DEVICE PARTITION_DEVICE(NVS_PARTITION)
#define NVS_PARTITION_OFFSET PARTITION_OFFSET(NVS_PARTITION)

#define GPS_HISTORY_ID 1

static struct nvs_fs fs;

int flash_init()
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
        LOG_ERR("Page Info konnte nicht gelesen werden %d", ret);
        return ret;
    }

    fs.sector_size = info.size;
    fs.sector_count = 3;

    ret = nvs_mount(&fs);
    if (ret)
    {
        LOG_ERR("NVS Mount fehlgeschlagen %d", ret);
        return ret;
    }

    LOG_INF("NVS Speicher erfolgreich eingebunden");

    return 0;
}

int save_2_flash(struct gps_data *new_fix)
{
    static struct flash_data history;

    int ret = nvs_read(&fs, GPS_HISTORY_ID, &history, sizeof(history));
    if (ret < 0)
    {
        history.count = 0;
        history.head = 0;
    }

    history.samples[history.head] = *new_fix;

    history.head = (history.head + 1) % SAMPLE_COUNT;
    if (history.count < SAMPLE_COUNT)
    {
        history.count++;
    }

    return nvs_write(&fs, GPS_HISTORY_ID, &history, sizeof(history));
}

void print_flash()
{
    static struct flash_data history;

    int ret = nvs_read(&fs, GPS_HISTORY_ID, &history, sizeof(history));
    if (ret < 0)
    {
        LOG_INF("Keine alten GPS Daten gefunden");
        return;
    }

    LOG_INF("%d / %d Einträgen", history.count, SAMPLE_COUNT);

    for (int i = 0; i < history.count; i++)
    {
        struct gps_data *fix = &history.samples[i];
        if (fix->has_fix == true)
        {
            LOG_INF("[%d] Lat: %.6f, Lon %.6f, Genauigkeit: %.1f m, (Fix: JA), Uhrzeit: %02d:%02d", i + 1, fix->latitude, fix->longitude, (double)fix->accuracy, fix->hour, fix->minute);
        }
        else
        {
            LOG_INF("[%d] Lat: %.6f, Lon %.6f, Genauigkeit: %.1f m, (Fix: NEIN), Uhrzeit: XX:XX", i + 1, fix->latitude, fix->longitude, (double)fix->accuracy);
        }
        k_msleep(100);
    }
}