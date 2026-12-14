// Siehe Dokumentation in temp.h

#include "main.h"
#include "temp.h"


// bekommt die ausgelesenen Temperaturdaten und bildet einen Mittelwert
int get_temp(double h_temp, double s_temp, double *avg_temp)
{
    if (avg_temp == NULL)
    {
        return -EINVAL;
    }

    *avg_temp = (h_temp + s_temp) / 2.0;

    return 0;
}