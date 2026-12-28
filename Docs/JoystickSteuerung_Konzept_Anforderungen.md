# Konzept und Anforderungen für die Joystick-Steuerung des Greifbandit

## 1. Zweck

Dieses Dokument beschreibt die Anforderungen an die Bedienung des Roboterarms und der mobilen Plattform über einen Pult-/Joystick-Controller. Der Schwerpunkt liegt auf einer Bedienung, bei der einzelne Motoren beziehungsweise Gelenke direkt gesteuert werden.

Das Dokument bündelt Anforderungen aus bisherigen Projektgesprächen und aus dem vorhandenen Quellcode. Es ist eine Soll-Spezifikation; dort, wo die aktuelle Implementierung davon abweicht, ist das ausdrücklich gekennzeichnet.

## 2. Ausgangssituation

Der vorhandene Controller [vision/roboarm_joystick.py](../vision/roboarm_joystick.py) unterstützt zwei Betriebsarten:

- **FAHREN**: Achsen 0 und 1 steuern die mobile Plattform.
- **ARM**: Die Bedienung wird auf Armfunktionen umgeschaltet.

Die aktuelle Implementierung ist für eine überwiegend direkte Motorsteuerung ausgelegt, enthält aber noch Mischformen:

- Die Achse 0 steuert im ARM-Modus weiterhin die Plattformdrehung und nicht einen einzelnen Arm-Motor.
- Die Achse 1 ist im ARM-Modus nicht als Gelenksteuerung implementiert.
- Die Tasten 0/2 verwenden feste Greiferwinkel.
- Die Tasten 1/3, 4/6 und 5/7 bewegen Handgelenk, Schulter beziehungsweise Ellbogen schrittweise.
- Die Schulter-Drehachse `SchulterDrehen` hat keine vollständige, konsistente Tastenbelegung.
- Die aktuelle Variable `arm_angles` enthält nur die Indizes 0, 1, 2 und 4, obwohl auch physischer Servo 5 verwendet werden soll.
- Die Namen aus der Benutzeroberfläche sollen ohne Leerzeichen sein: `Ellbogen` und `SchulterDrehen`.

Die vorhandene Firmware [firmware/roboarm/roboarm.ino](../firmware/roboarm/roboarm.ino) interpretiert Serielle Befehle wie `M <Servo> <Winkel>`. Damit können einzelne Motoren direkt angesprochen werden.

## 3. Zielkonzept

### 3.1 Einzelmotorsteuerung

Der Joystick soll den Roboterarm nicht primär als kartesisches Koordinatenmodell beziehungsweise inverse Kinematik bedienen. Das Ziel ist eine direkte Joint-/Motorsteuerung:

- Eine Bewegung einer Achse oder Taste ändert gezielt einen konfigurierten Motor/Gelenkwinkel.
- Das hoch/runter oder links/rechts einer Eingabe wird nicht automatisch in eine Endeffektor-X/Y/Z-Bewegung übersetzt.
- Der Benutzer muss jederzeit erkennen können, welcher Motor gerade zugeordnet ist.
- Die Zuordnung soll konfigurierbar beziehungsweise in der Bedienoberfläche sichtbar sein.

Beispiel: Eine Auf-/Abwärtsbewegung eines Joysticks kann ein ausgewähltes Gelenk öffnen/schließen oder aufwärts/abwärts bewegen. Das ist eine direkte Gelenkbewegung und keine Bewegung des Greifers in einer virtuellen X/Y/Z-Zelle.

### 3.2 Betriebsarten

Mindestens folgende Betriebsarten sind vorzusehen:

1. **FAHREN**
   - Steuerung der mobilen Plattform.
2. **ARM**
   - Direkte Steuerung einzelner Roboterarm-Gelenke.
3. **Schutz-/Stoppzustand**
   - Keine Bewegungsbefehle; sofortiges Anhalten.

Eine Umschaltung in den ARM-Modus darf nicht unkontrolliert auf einen vorherigen Winkel springen. Eine Umschaltung in den Fahrmodus muss laufende Armbewegungen stoppen beziehungsweise sperren.

## 4. Mechanische Motorzuordnung

Die folgende Zuordnung ist die Soll-Sicht und muss mit der finalen Verdrahtung übereinstimmen:

| Servo-/Motorname | Physischer Servo-Index | Hardware-Pin in der aktuellen Firmware | Status |
| --- | --- | --- | --- |
| Greifer | 0 | 5 | Soll direkt steuerbar sein |
| Handgelenk | 1 | 7 | Soll direkt steuerbar sein |
| Ellbogen | 2 | 6 | Soll direkt steuerbar sein |
| Schulter | 4 | 8 | Soll direkt steuerbar sein |
| SchulterDrehen | 5 | 9 | Soll direkt steuerbar sein |
| Nicht angeschlossene Reserveposition | 3 | – | Nicht verwendet |

Die Namen dürfen keine Leerzeichen enthalten. Die kanonischen Namen sind `Greifer`, `Handgelenk`, `Ellbogen`, `Schulter` und `SchulterDrehen`.

## 5. Verbindliches Pultlayout laut Skizze

Die bereitgestellte Skizze ist die verbindliche Soll-Belegung für dieses Dokument. Von ihr abweichende, ältere Tabellen oder Aussagen beschreiben ausschließlich den Ist-Zustand des vorhandenen Codes und dürfen nicht als Freigabe des Layouts verwendet werden.

| Pulttaste/-richtung | Erkennung | FAHREN-Modus | ARM-Modus |
| --- | --- | --- | --- |
| oben | Achse 1+ | Nach vorne fahren | Keine Belegung |
| unten | Achse 1- | Nach hinten fahren | Keine Belegung |
| links | Achse 0- | Links drehen | Unteres Drehgelenk (`SchulterDrehen`) nach rechts |
| rechts | Achse 0+ | Rechts drehen | Unteres Drehgelenk (`SchulterDrehen`) nach links |
| Y | Taste 0 | Keine Belegung | Greifer öffnen |
| B | Taste 1 | Keine Belegung | Handgelenk drehen |
| A | Taste 2 | Keine Belegung | Greifer schließen |
| X | Taste 3 | Keine Belegung | Handgelenk drehen |
| L1 | Taste 4 | Keine Belegung | Schulter heben |
| R1 | Taste 5 | Keine Belegung | Ellbogen heben |
| L2 | Taste 6 | Keine Belegung | Schulter senken |
| R2 | Taste 7 | Keine Belegung | Ellbogen senken |
| SELECT | Taste 8 | Umschalten in ARM | Umschalten in FAHREN |
| START | Taste 9 | Keine Belegung | Arm in die Home-Position stellen |

Die Skizze ordnet Achse 0 im ARM-Modus dem unteren Drehgelenk zu. Dieses Gelenk wird bis zur hardwareseitigen Bestätigung als `SchulterDrehen` geführt. Die Achse 1 ist im ARM-Modus nicht belegt.

Für die Tastepaare gilt:

- Taste 0 und Taste 2 öffnen beziehungsweise schließen den Greifer.
- Taste 1 und Taste 3 sind gemeinsam dem Handgelenk zugeordnet; die genaue Zuordnung der beiden Drehrichtungen ist durch die Motor-/Controller-Hardware zu bestätigen.
- Taste 4 und Taste 6 heben beziehungsweise senken die Schulter.
- Taste 5 und Taste 7 heben beziehungsweise senken den Ellbogen.
- Taste 8 wechselt den Betriebsmodus.
- Taste 9 fährt den Arm in die Home-Position.

Die Vorzeichen/Achsenrichtungen der realen Linux-Joysticktreiber und die genaue positive beziehungsweise negative Motorrichtung können von der Skizzenrichtung abweichen und sind mit der Hardwarediagnose zu bestätigen. Bis dahin ist diese Matrix die Soll-Sicht, keine Freigabe für unkontrollierte Dauerbewegungen.

## 5.1 Aktueller Ist-Zustand der Implementierung

Diese Tabelle beschreibt den aktuell vorhandenen Code. Sie ist keine Freigabe eines endgültigen Layouts.

| Eingabe | FAHREN-Modus | ARM-Modus |
| --- | --- | --- |
| Achse 0 | Links/rechts: Plattform drehen | Aktuell Plattformdrehbefehle; noch nicht auf `SchulterDrehen` umgestellt |
| Achse 1 | Vorwärts/rückwärts: Plattform fahren | Keine Arm-Gelenkzuordnung |
| Taste 0 | Keine Armfunktion | Greifer auf festen Winkel 25° |
| Taste 1 | Keine Armfunktion | Handgelenk reduzieren |
| Taste 2 | Keine Armfunktion | Greifer auf festen Winkel 110° |
| Taste 3 | Keine Armfunktion | Handgelenk erhöhen |
| Taste 4 | Keine Armfunktion | Schulter erhöhen |
| Taste 5 | Keine Armfunktion | Ellbogen erhöhen |
| Taste 6 | Keine Armfunktion | Schulter reduzieren |
| Taste 7 | Keine Armfunktion | Ellbogen reduzieren |
| Taste 8 | Umschaltung FAHREN → ARM | Umschaltung ARM → FAHREN |
| Taste 9 | Keine Funktion | Keine Funktion |

Die Werte 25° und 110° für den Greifer sind aktuelle feste Endpunkte beziehungsweise Zwischenpositionen und noch keine freigegebene finale Greifmechanik.

## 6. Soll-Funktionsanforderungen

### 6.1 Direkte Achssteuerung

- Im FAHREN-Modus steuern Achse 0 und Achse 1 gemäß der verbindlichen Matrix die Plattform.
- Im ARM-Modus steuert Achse 0 das untere Drehgelenk `SchulterDrehen`; Achse 1 ist nicht belegt.
- Fahrbefehle dürfen nicht parallel zur Armbewegung ausgeführt werden.
- Der positive und negative Ausschlag einer Achse müssen das zugeordnete Gelenk in zwei entgegengesetzten Richtungen bewegen.
- Eine neutrale Achse darf kein weiteres Motorkommando senden oder muss eine definierte Zustandsänderung (Stop für dieses Gelenk) auslösen.
- Tote Zone/Deadzone muss konfigurierbar sein.
- Wiederholbefehle sind beim Halten einer Achse erlaubt, jedoch nicht schneller als ein konfigurierbares Wiederholintervall.

### 6.2 Direkte Tastenschaltsteuerung

- Eine Taste darf ein Gelenk zuordnen und beim Halten schrittweise bewegen.
- Eine Taste darf nicht ohne Loslassen einen unendlichen Dauerlauf auslösen.
- Die Tastenzuordnung soll pro Controllerprofil konfigurierbar sein.
- Jede Taste soll für den Benutzer visuell beziehungsweise in einer Konsole eindeutig lesbar sein.
- Das System soll einen Wiederholmodus beim Tastendruck unterstützen, aber bei Loslassen stoppen.

### 6.3 Gelenkauswahl

Die verbindliche Skizze verwendet keine Gelenkauswahl. Ein Auswahl-/Shift-Konzept darf nur als optionales alternatives Profil vorgesehen werden und darf das freigegebene feste Layout nicht ersetzen, solange dieses Profil nicht separat freigegeben ist:

- Ein Gelenk wird ausgewählt.
- Eine Achse bewegt das ausgewählte Gelenk direkt.
- Die aktuelle Auswahl wird auf der Konsole angezeigt.
- Optional können feste Tastengruppen einzelne Gelenke direkt auswählen.

Diese Variante ist eine Alternative zur festen Zuordnung aller Achsen zu festen Motoren und muss mit einem festen Layout verglichen werden.

### 6.4 Plattform

- Die Plattformsteuerung bleibt in einem separaten FAHREN-Modus.
- Beim Wechsel ARM → FAHREN und FAHREN → ARM müssen laufende Fahrbefehle gestoppt werden.
- Fahrbefehle müssen im ARM-Modus gesperrt sein, außer für eine ausdrücklich freigegebene kombinierte Not-/Prüffunktion.

### 6.5 Winkel- und Grenzwertverwaltung

- Jeder Motor benötigt einen eigenen minimalen und maximalen Winkel.
- Der Sollwinkel darf nicht außerhalb des konfigurierten Bereichs liegen.
- Die aktuell bekannten Grenzwerte müssen als Konfigurationsdaten statt als verstreute Sonderfälle verwaltet werden.
- Der Controller muss bei Grenzwerten nicht weiter gegen den Anschlag senden.
- Der Controller muss den letzten gültigen Sollwinkel nachverfolgen.
- Bei Neustart oder Verbindungsverlust dürfen keine impliziten 90°-Annahmen als sichere Bewegungsfreigabe verwendet werden.

## 7. Sicherheitsanforderungen

### 7.1 Verbindungs- und Startzustand

- Vor dem ersten gültigen externen Kommando dürfen keine Servosignalimpulse gesendet werden.
- Nach einem Firmware-Neustart muss der sichere Zustand aktiv sein.
- Bei Verbindungsabbruch zum Controller muss die ESP-Steuerung einen Stop ausführen.
- Nach Wiederverbindung darf keine Altbewegung automatisch fortgesetzt werden.
- Der Benutzer muss eine neue Freigabe erhalten beziehungsweise einen gültigen Startbefehl senden.
- Eine Bewegung darf erst nach einer gültigen, expliziten Controller-/ESP-Verbindung starten.

Diese Anforderungen stehen in Verbindung zu den bisherigen Besprechungen zur unerwünschten Motorpositionierung und fehlenden PWM-Signalen bei nicht freigegebenen Motoren.

### 7.2 Laufende Bewegung

- Bei Achsenneutralstellung beziehungsweise Tastloslassen muss die Bewegung des entsprechenden Motors stoppen.
- Ein globaler Stopp muss alle Fahrmotoren und Armbewegungen stoppen.
- Bei Umschaltung des Betriebsmodus muss ein Stopp gesendet werden.
- Bei ungültigen, unbekannten oder nicht lesbaren Eingaben darf keine Bewegung ausgeführt werden.
- Bei Verlust der Verbindung ist ein definierter Timeout erforderlich.

### 7.3 Hardware- und Mechanikschutz

- Mechanische Endanschläge und zulässige Winkelbereiche sind vor Freigabe zu prüfen.
- Für Servos mit anderer Mechanik oder begrenztem Hub dürfen keine allgemeinen 0–180°-Grenzen angenommen werden.
- Tests mit geringer Geschwindigkeit und starker mechanischer Beaufsichtigung sind erforderlich.
- Eine Hardware-Endschalter-/Encoderstrategie soll für spätere sichere Referenzierung geprüft werden.

## 8. Kommunikation

- Der Controller sendet nur ASCII-Serialbefehle, zum Beispiel `M <Servo> <Winkel>` für einen einzelnen Motor.
- Fahrbefehle bleiben als bestehende Befehle wie `DRIVE_F`, `DRIVE_B`, `STOP` vorgesehen.
- Unbekannte Befehle dürfen nicht als Bewegung interpretiert werden.
- Der Controller soll den Verbindungsstatus anzeigen.
- ESP-Antworten sollen für Diagnosezwecke auf der Konsole sichtbar sein.
- Wiederholbefehle sollen eindeutig vom einmaligen Umschalt-/Aktionsbefehl getrennt sein.

## 9. Akzeptanzkriterien

Die Umsetzung gilt als erfüllt, wenn:

 1. Im ARM-Modus bewegt jede dokumentierte Achsen-/Tastenrichtung genau einen zugeordneten Motor.
 2. Keine Armbewegung wird als inverse Kinematik oder kartesische Endeffektorbewegung ausgeführt.
 3. Die Zuordnung von `Ellbogen` und `SchulterDrehen` ist konsistent und enthält keine Leerzeichen.
 4. Alle fünf vorhandenen Motoren können einzeln angesprochen werden.
 5. Neutralposition oder Loslassen beendet die Bewegung des zugeordneten Motors.
 6. Umschalten des Betriebsmodus führt zu einem Stop.
 7. Bei ESP-/Controller-Verlust werden keine weiteren Bewegungsbefehle gesendet.
 8. Vor einem externen Kommando werden keine Servosignale ausgegeben.
 9. Motorüberfahrungen über konfigurierte Winkelgrenzen werden verhindert.
10. Die tatsächliche Tasten-/Achsenbelegung ist in der Konsole und Dokumentation identisch.
11. Tests decken Modusumschaltung, feste und wiederholte Befehle, Grenzwerte und Stop bei Verbindungsverlust ab.

## 10. Offene Entscheidungen

Die folgenden Punkte müssen vor der finalen Pultbelegung entschieden werden:

1. Welche Winkel sind für jeden Motor mechanisch zulässig?
2. Sind die beiden Richtungen von Taste 1/3 beim Handgelenk final eindeutig (Taste 1 links, Taste 3 rechts oder umgekehrt)?
3. Welche Winkel beziehungsweise Bewegungssequenz definiert die Home-Position für Taste 9?
4. Soll Achse 0 im ARM-Modus kontinuierlich oder nur in Winkelschritten bewegt werden?
5. Soll die Steuerung auf einem oder auf zwei USB-Joysticks laufen?
6. Welche Controller-/Gerätenamen und Tastenzahlen sind hardwareseitig stabil?
7. Ist `SchulterDrehen` nach mechanischer Prüfung die tatsächlich gemeinte Zuordnung des unteren Drehgelenks?
8. Ist ein globaler `STOP` zusätzlich zur Skizze hardware- oder softwareseitig vorgesehen?

## 11. Vorschlag für die nächste Spezifikationsphase

Für die nächste Iteration sollte eine konkrete Matrix als freigegebenes Layout erstellt werden:

- Controller-Gerät beziehungsweise Joystick-Achsennummern,
- Taste,
- Betriebsmodus,
- Motorname,
- Richtung positiv/negativ,
- Winkeländerung je Schritt,
- Wiederholintervall,
- mechanische Grenzwerte,
- erwarteter Befehl.

Erst nach dieser Matrix sollte das Layout in Code und Firmware implementiert werden.

## 12. Verwendete Quellen im Repository

- [vision/roboarm_joystick.py](../vision/roboarm_joystick.py): aktuelle Modi, Achsen-, Tasten- und Serialbefehlslogik.
- [tests/test_roboarm_joystick.py](../tests/test_roboarm_joystick.py): bestehende Tests für Achsen, Befehlsbildung, Motorgrenzen und Modusumschaltung.
- [firmware/roboarm/roboarm.ino](../firmware/roboarm/roboarm.ino): Firmwarebefehle und Hardware-Pins.
- [Readme.md](../Readme.md): Projektziel und Produktvision.