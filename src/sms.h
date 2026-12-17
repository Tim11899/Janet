#pragma once



/* Vorwaertsdeklaration fuer Geraete-Konfiguration aus flash.h */
struct device_config;

/* Aktionen, die von der main()-State-Machine ausgefuehrt werden muessen */
enum sms_action
{
    SMS_ACT_NONE = 0,
    SMS_ACT_GET_STATUS, /* Sensordaten, Signalstaerke, hw_status & aktive Sensoren senden */
    SMS_ACT_GET_POS,    /* GPS-Fix ermitteln und Position senden */
    SMS_ACT_REBOOT      /* Systemneustart ausfuehren */
};

int sms_module_init(void);

void sms_set_config_ptr(struct device_config *cfg);

int sms_send_message(const char *phone_number, const char *text);

int sms_send_to_all(const char *text);

enum sms_action sms_get_pending_action(char *reply_number, size_t max_len);

void sms_module_deinit(void);