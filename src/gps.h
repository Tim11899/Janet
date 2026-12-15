#pragma once

struct gps_data
{
    double latitude;   // Breitengrad
    double longitude;  // Längengrad
    float accuracy;    // Genauigkeit
    bool has_fix;      // true wenn gültiger GPS Fix vorliegt
};

int gps_init();

int get_location(struct gps_data *data);