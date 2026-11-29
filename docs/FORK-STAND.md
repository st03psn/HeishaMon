# Fork st03psn/HeishaMon: Stand und Übergabe

Stand: 29.11.2026. Dieses Dokument ist für jeden, der hier weiterarbeitet (auch für eine neue Claude-Session). Es gehört nur zum Fork und wird **nicht** ans Original geschickt (der Ordner `docs/` bleibt draußen, siehe [UPSTREAM-EINREICHEN.md](UPSTREAM-EINREICHEN.md)).

Gegenstück für die Home-Assistant-Integration: `docs/FORK-STAND.md` im Repo `st03psn/heishamon-homeassistant`.

## 1. Ziel

HeishaMon-Firmware und Home-Assistant-Integration (Domain `aquarea`) so ausbauen, dass eine Anlage sicher und nachvollziehbar läuft:

1. **Sicherheit der Firmware** (Webanmeldung, HTTPS, Einrichtungs-WLAN nur auf Knopfdruck, Vorlaufgrenze): erledigt.
2. **Schnittstelle zu Home Assistant** (Selbstauskunft, Befehlsbündel mit Quittung, Grundsicherung bei HA-Ausfall, Zugangsstatus): erledigt.
3. **Regelung als Teil der Integration** statt vieler Einzelautomationen (Schritt „I4“): in Arbeit, zuerst nur im Schattenmodus.
4. **Alles beim Original einreichen:** vorbereitet, noch nichts eingereicht.

## 2. Zweige und Arbeitsweise

| Zweig | Zweck |
|---|---|
| `develop` | Entwicklung. Alle PRs gehen hierher, Squash-Merge. |
| `main` | Release-Zweig des Forks. Enthält 6 Commits (5 mit „TEST ONLY“, der älteste mit „Fork only“): Formulare und Workflow für den Meldeknopf der Wärmepumpen-Berichte (`.github/ISSUE_TEMPLATE/heatpump-*.yml`, `.github/scripts/heatpump-reports.js`, `.github/workflows/heatpump-reports.yml`). Diese **nie** nach `develop` oder ans Original geben. Nachziehen: `develop` in `main` mergen. |
| `claude/tender-cerf-w51p9b` | Der einzige Zweig, auf den die Claude-Session pushen darf. Pro Aufgabe wird er neu von `origin/develop` angelegt. |
| `upstream-*`, `web-login` | Vorbereitete Zweige fürs Original, teilweise **veraltet**, siehe [UPSTREAM-EINREICHEN.md](UPSTREAM-EINREICHEN.md). |

Ablauf eines Schritts (so wurde bisher gearbeitet):

1. Ein Autor-Agent baut genau einen PR als Entwurf gegen `develop`, mit Tests und Doku.
2. Ein **unabhängiger** Prüf-Agent liest den Diff (ohne die Sicht des Autors), lässt die Tests laufen und meldet nur belegte Fehler mit Datei, Zeile und Szenario.
3. Befunde gehen an den Autor, danach eine zweite Prüfung der Änderung.
4. CI grün (beide Boards bauen, alle Host-Tests), dann Squash-Merge mit `expectedHeadSha`.
5. Der Mensch flasht. Hardwaretests werden gesammelt und einmal gemacht (Liste in Abschnitt 5).

Regeln:

* Größere Arbeit erst nach einem ausdrücklichen „los“ des Besitzers beginnen.
* Rückfragen vorher stellen, nicht mittendrin.
* Commit-Nachrichten enden mit den Zeilen `Co-Authored-By: …` und `Claude-Session: <URL>` laut Vorgabe der Session; PR-Texte enden mit `🤖 Generated with [Claude Code](https://claude.com/claude-code)` und der Session-URL.
* Keine persönlichen Daten in öffentlichen Repos (Entity-Namen, Räume, Zeiten und Werte der Anlage, Adressen).
* Die Session darf nur Tags nicht pushen (`403`): Release-Tags setzt der Besitzer (Abschnitt 6).

## 3. Was fertig ist (alle in `develop`)

| PR | Inhalt |
|---|---|
| #19 | Webserver entscheidet über eine Anfrage, **bevor** sie bearbeitet wird (alle Header zuerst, ein Entscheidungspunkt `WEBSERVER_CLIENT_REQUEST`). Dazu Host-Tests (`tests/webserver`) und mehrere Fehlerkorrekturen (Multipart, Websocket, Rückgabewert -1, Log-Überläufe). |
| #20, #21 | Optionale Webanmeldung: Passwort (PBKDF2-HMAC-SHA256), Sitzungs-Cookie, API-Schlüssel (`Authorization: Bearer`), Routentabelle mit Standard „verboten“, Host-/Origin-/Sec-Fetch-Site-Prüfung, Sperre nach Fehlversuchen. Tests `tests/webauth`. |
| #22 | Einrichtungs-WLAN nur auf Knopfdruck (kurz drücken 50 ms bis 3 s; Werksreset über 10 s), `hotspot_auto`, Wiederholung alle 30 s. Tests `tests/setupap`. |
| #23 | Vorlaufgrenze je Heizfläche (Heizen max., Kühlen min.) direkt im Board, mit Wächter und MQTT-Status `<base>/flowlimit/…`. Tests `tests/flowlimit`. |
| #24, #27 | HTTPS (nur ESP32-S3): selbst erzeugtes ECDSA-P-256-Zertifikat (`<hostname>.local`) oder eigenes, Fingerabdruck auf der Seite, HTTP-Modus An / Weiterleiten / Aus. Tests `tests/https` (baut mbedtls 3.6.6). |
| #25, #28 | Anmeldung und HTTPS stehen direkt unter *Einstellungen → System* (kein eigenes Untermenü). |
| #26 | CI veröffentlicht Fork-Releases, die die Integration installieren kann (Namen siehe Abschnitt 6). |
| #29 | Zugangsstatus als MQTT (retained): `<base>/access/login`, `https`, `http_mode`, `fingerprint`. Nie ein Geheimnis. Tests `tests/access`. |
| #30 | Schnittstelle zu HA: `<base>/info`, Befehlsbündel `<base>/commands/bundle` mit Antwort auf `<base>/commands/result`, **Grundsicherung** (`<base>/failsafe/heartbeat`, `<base>/failsafe/state`). Einstellungen unter *System → Failsafe*, standardmäßig aus. Tests `tests/f2` und `Tools/test_commands.py`. |

Details der Themen: [MQTT-Topics.md](../MQTT-Topics.md), [README.md](../README.md), [AGENTS.md](../AGENTS.md).

### Die Prüfungen laufen so

```bash
python3 tests/webserver/run_tests.py   # Webserver (beide Puffergrößen)
python3 tests/webauth/run_tests.py     # Anmeldung
python3 tests/https/run_tests.py       # TLS (lädt mbedtls einmal)
python3 tests/setupap/run_tests.py     # Einrichtungs-WLAN, Tasten
python3 tests/flowlimit/run_tests.py   # Vorlaufgrenze
python3 tests/access/run_tests.py      # Zugangsstatus
python3 tests/f2/run_tests.py          # HA-Schnittstelle (lädt ArduinoJson einmal)
python3 tests/modbus/run_tests.py
python3 Tools/test_commands.py
python3 Tools/test_decode.py
Examples/Rules/run_tests.sh
```

Die Builds beider Boards (ESP8266 und ESP32-S3) laufen nur in der CI (`.github/workflows/main.yml`, gut 12 Minuten). Kerne: `esp8266:esp8266@3.1.2`, `esp32:esp32@3.3.11`.

## 4. Entscheidungen des Besitzers (nicht neu aufrollen)

* Hotspot nur auf Knopfdruck. Kein offener Zugang bei WLAN-Ausfall.
* HTTPS: selbst erzeugtes Zertifikat, eigenes möglich. HTTP bleibt und lässt sich abschalten.
* Anmeldung und HTTPS stehen im Reiter *System*, nicht in einem eigenen Menü. Kurze Texte.
* Zertifikat-Name `heishamon.local` (aus dem Hostnamen).
* Die Integration spricht HTTPS auch mit selbst signiertem Zertifikat (Fingerabdruck).
* Firmware-Updates über HA aus dem Fork (die Integration bietet den Fork als Quelle an).
* Hardwaretests gesammelt und einmal am Ende.
* Die Grundsicherung ist ab Werk aus.

## 5. Offen

**Hardwaretests (nur ESP32-S3 getestet, ESP8266 nur in der CI gebaut):**

1. Vorlaufgrenze: Zustand 1 nach 5 Minuten, Wächter greift.
2. WLAN-Ausfall und Wiederkehr (Hotspot-Verhalten, Neuverbindung).
3. HTTPS: Zeiten der Handshakes im Log, drei gleichzeitige Verbindungen.
4. Langzeit mit MQTT-Ausfall (ESP32).
5. F2 auf dem Gerät: `<base>/info` stimmt, Bündel mit gültigen und ungültigen Einträgen, Antwort kommt, Grundsicherung löst nach der Zeit genau einmal aus (erst scharf nach dem ersten Herzschlag), Zustand 3 feuert nie.
6. ESP8266: Stack bei „Failsafe-Liste speichern“ (rund 1,3 KB zusätzlich geschätzt, nicht gemessen); Bündel mit 10 Befehlen.

**Prozess:**

* `develop` ist zwei PRs (#29, #30) vor `main`: `develop` nach `main` mergen und die 6 Fork-Commits (5 „TEST ONLY“, 1 „Fork only“) behalten.
* Release-Tag `v4.4.1-st03psn.1` setzen (der Besitzer; Weboberfläche: *Releases → Draft a new release*, Ziel `main`). Danach prüfen, dass die vier Dateien `HeishaMon.ino.esp32-v…/d1-v….bin/.md5` da sind und HA das Update erkennt.
* Die Grundsicherung auf dem Board einschalten, sobald HA den Herzschlag sendet (Integration, Option „Failsafe-Herzschlag senden“, kommt mit Schritt I4).

**Bekannte Grenzen von #30** (stehen auch in `MQTT-Topics.md`):

* Das Ergebnis eines Bündels meldet nur, was der Befehlscode weiß: die meisten Befehle nehmen jede Nutzlast (wie `commands/<name>`), „angenommen“ heißt „gebaut und eingereiht“, nicht „von der Wärmepumpe übernommen“.
* Ein Bündel größer als der MQTT-Puffer (1024 Byte) wird vom Client verworfen und bekommt keine Antwort: keine Antwort = unbekannt, erneut senden.
* Speichern der Einstellungen im „scharfen“ Zustand startet das Zeitfenster der Grundsicherung neu.

## 6. Release des Forks

Name und Ablauf stehen im [README](../README.md) („Releases of this fork“) und in [AGENTS.md](../AGENTS.md). Kurz: Tag `v<Upstream-Version>-st03psn.<n>` auf `develop` oder `main` pushen; die CI veröffentlicht ein normales Release mit `HeishaMon.ino.esp32-v<ver>.bin`, `HeishaMon.ino.d1-v<ver>.bin` und je einer `.md5`. Genau diese Namen liest die Integration (`custom_components/aquarea/update.py`). Nicht umbenennen.

## 7. Nächste Schritte (Reihenfolge)

1. Besitzer flasht den aktuellen Stand und macht die Hardwaretests aus Abschnitt 5 (Punkt 5 braucht den Herzschlag aus Schritt 3).
2. Release-Tag und `main` nachziehen.
3. **Schritt I4 (Integration):** Regelmodule im Schattenmodus, ein Schiedsrichter je Stellgröße. Stand im Repo `heishamon-homeassistant`, Datei `docs/FORK-STAND.md`.
4. **Beim Original einreichen:** Plan in [UPSTREAM-EINREICHEN.md](UPSTREAM-EINREICHEN.md). Die vorbereiteten Zweige müssen vorher auf den heutigen `develop`-Stand gebracht werden.
5. Danach die „innovativen“ Punkte, die der Besitzer nach den Grundlagen entscheiden will: Selbstvermessung der Anlage, datenbasierter hydraulischer Abgleich, vorausschauende Regelung mit dem Haus als Speicher, COP-Kennfeld, Blockbetrieb, vorausschauende Wartung, Vereisungsvorhersage, Auswertung von Änderungen, Absichten (Intents) in der Firmware, Erklärbarkeit der Regelentscheidungen.
