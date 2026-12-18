# Bachelorarbeit

## Thema: Softwareentwicklung eines energieeffizienten Multitrackers für Lokalisierungsanwendungen

**Projektname**: Janet (Just A Neatly Engineered Tracker)

![Unser Logo](logo2.jpeg)
---

## Highlights & Hauptfunktionen

* **GNSS / GPS-Ortung**: 
  * Asynchrone Positionsbestimmung über die nRF Modem GNSS API.
  * Effiziente Thread-Synchronisation über Zephyr-Semaphoren (`k_sem_give` / `k_sem_take`) während der Satellitensuche (PVT-Auswertung).
* **Dauerhafte Flash-Speicherung (NVS)**:
  * Ausfallsicheres Non-Volatile Storage Subsystem (Zephyr NVS) in der `storage_partition`.
* **Bewegungs- & Sturzerkennung (ST LSM6DSOX 6-Achsen IMU)**:
  * Erfassung von Neigung mittels I2C-Bus.
  * Hardware-Interrupt (INT1) zur sofortigen Alarmierung bei freiem Fall (Freifall-Erkennung ab ca. 20 cm).
  * Energieoptimierter Betrieb durch Deaktivierung des Gyroskops.
* **Magnetische Anbringung (TI TMAG5273 3D Hall-Sensor)**:
  * 3D-Magnetfeldmessung über I2C-Bus.
  * Erkennung, ob der Tracker an einer metallischen/magnetischen Oberfläche angebracht ist.
  * Ultra-Low-Power Schlafmodus (5 nA im Idle) mit Wake-up-Messung.
* **Akkumodul & Spannungsüberwachung**:
  * Präzise Spannungsmessung in Volt und Prozentberechnung über Zephyr SAADC.
  * Schaltbarer Spannungsteiler per GPIO zur Vermeidung permanenter Leckströme.
* **Interrupt-gesteuerte Tasterbedienung**:
  * Unterscheidung zwischen kurzem Tastendruck (Status/Wakeup) und langem Tastendruck (Alarmmodus an/aus).
  * Software-Entprellung (50 ms) und zeitbasierte Logik über Zephyr Delayable Work.
* **Statusanzeige über LEDs**:
  * Entkoppeltes, nicht-blockierendes Blinken und Leuchten über Hintergrund-Workqueues.
  * Visuelle Signalisierung von Bootvorgang, Mobilfunkverbindung, Alarmzustand und Systemfehlern.
* **Innentemperatur-Monitoring**:
  * Kombinierte Auswertung und Mittelwertbildung der integrierten Temperatursensoren von IMU und Hall-Sensor.

---

## Hardware & Systemarchitektur

### Hardware-Komponenten
* **Mikrocontroller**: Nordic nRF9151 SiP.
* **Development Kit**: nRF9151 DK Board.
* **Sensorik**:
  * **LSM6DSOX**: 3D-Beschleunigungssensor.
  * **TMAG5273**: 3D-Hall-Effekt-Sensor.
  * **Interne ADC-Messung** Spannungsteiler am ADC-Pin.

---

## Autor

* **Autor**: Tim Schäfer
* **Organisation**:  
  Technische Hochschule Mittelhessen  
  Campus Gießen  
  Fachbereich Elektro- und Informationstechnik
* Dieses Dokument und das Logo wurden mithilfe von KI erstellt.

