/*
        JANET Multi-Tracker
        button.c Interrupt Handler und Entprellung
        erfolgreich getestet mit SDK Version 3.4.2 und nRF9151 DK Board 5.12.2026 Tim Schäfer

        wichtige Header-Dateien:
        zephyr/kernel.h
        zephyr/logging/log.h
        zephyr/devicetree.h
        zephyr/drivers/gpio.h
        button.h
        und Standard C Librarys

        wichtige prj.conf Einstellungen:
        CONFIG_LOG=y
        CONFIG_LOG_MODE_IMMEDIATE=n
        CONFIG_LOG_DEFAULT_LEVEL=3
        CONFIG_GPIO=y

        Um den geplanten Sleepmode des nRF nicht mit unnötigen Tasterabfagen zu stören wurde sich für ein Interrupt entschieden.
        Dieser wird in der button_init() Funktion konfiguriert.

        Desweiteren wurde sich für einen Alias Namen entschieden, in diesem Fall "btn1", diese funktionieren ähnlich wie Zeiger in C
        und können in der app.overlay auf verschiedene OnBoard oder externe Taster zeigen. Was ermöglicht diese .c Datei mittels DK Board zu testen
        und später auf externe Taster umzusteigen ohne in der .c Datei Codezeilen anpassen zu müssen.

        Als Entprellung wurde sich für eine Software-Entprellung entschieden, diese hat den Vorteil, dass sie sehr flexibel ist und keine zusätzliche Hardware benötigt.
        Als Entprellzeit sind zurzeit 50ms vorgesehen.

        Laut ausschreibung soll der Taster einen kurzen Tastendruck (button_short) und einen langen Tastendruck (button_long) unterscheiden können.
        Als Schwelle für einen langen Tastendruck sind zurzeit 2s vorgesehen.

        Die unterscheidung findet in der button_isr() Funktion statt, diese wird durch den Taster-Interrupt aufgerufen.
        Dort wird pro Flankenwechsel des Tatsters die aktuelle Zeit in ms ermittelt und mit der Zeit des letzten Tastendrucks verglichen.
        Wird der Taster innerhalb der Entprellzeit erneut gedrückt, wird der Interrupt ignoriert.

        Sobald der Taster einmal gedrückt wurde (Flanke von 0 auf 1) wird ein Test flag resettet
        welches später erkennt ob der taster nach einem langen oder kurzen Tastendruck losgelassen wurde (Flanke von 1 auf 0).
        Und es wird ein Delayable Work (Timer) gestartet welcher nach der zuvor definierten Zeit die button_long_press_hanfler() Funktion aufruft.
        Hier wird das Flag gesetzt da ein langer Tastendruck erkannt wurde. Und die Wakeup Reason wird auf button_long gesetzt
        was später im main Programm wichtig sein wird um zu unterscheiden warum der Nrf aus dem SleepMode aufwacht.

        Falls der Tatser vor ablauf der Zeit losgelassen wird wird der Timer abgebrochen und als Kurzer Tastendruck erkannt.
        Und die Wakeup Reason wird auf button_short gesetzt.

*/

#pragma once

int button_init();
