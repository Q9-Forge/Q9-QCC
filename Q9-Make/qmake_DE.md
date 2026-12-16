# qmake

Erstellt Q9-Projekte anhand einer `q9makefile`-Datei und Toolchain-Konfiguration.

## Aufruf

```text
qmake [Optionen] [Ziel]
qmake -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `-n`, `--dry-run` | Befehle nur anzeigen, nicht ausführen |
| `-v` | Zielstatus während des Builds anzeigen |
| `-vv` | Ausgeführte Befehle und detaillierte Abhängigkeitsprüfungen anzeigen |
| `-f <datei>`, `--file <datei>` | `<datei>` anstelle von `./q9makefile` verwenden |
| `-C <dir>`, `--config-dir <dir>` | `<dir>/qmake.conf` für Toolchain-Einstellungen lesen |
| `-P <name>`, `--profile <name>` | Nur die Konfiguration `<name>` ausführen |
| `-D<NAME>=<wert>` | Build-Variable auf der Kommandozeile überschreiben |
| `--list-configs` | Konfigurationsabschnitte der Projektdatei auflisten |
| `--dump-config` | Variablen der mit `-P` gewählten Konfiguration ausgeben |
| `--dump-rules` | Regeln und Befehle der mit `-P` gewählten Konfiguration ausgeben |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qmake` ist das portierbare Build-Werkzeug der Q9-Toolchain. Es liest Ziele, Variablen und Abhängigkeitsregeln aus `./q9makefile` (oder der mit `-f` angegebenen Datei) zusammen mit Toolchain-Profilen aus `qmake.conf`.

Wird kein Ziel angegeben, erstellt `qmake` das globale Standardziel oder das erste Ziel jedes passenden Konfigurationsprofils.

Die Ausgabe der Rezepte wird mitgeschnitten und bei Fehlern oder mit `-vv` gezeigt. Ziele, die in der Variable `INTERACTIVE` stehen (zum Beispiel `INTERACTIVE = start`), laufen direkt am Terminal ohne Mitschnitt und können so mit dem Benutzer sprechen.

## Beispiele

```text
qmake
qmake -P MQM -v
qmake -n -f project.q9make clean
qmake --list-configs
```
