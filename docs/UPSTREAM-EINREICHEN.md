# Alles beim Original einreichen: Plan und Stand

Stand: 04.12.2026. Betrifft zwei Originale:

* Firmware: `heishamon/HeishaMon` (Zweig `main`)
* Integration: `kamaradclimber/heishamon-homeassistant` (Zweig `main`)

**Neu eingereicht:** Schritt 1 als PR #1145 (02.12.2026, vom PC des Besitzers mit `gh`, Weg B). CI des Originals grün, noch keine Antwort.

Dazu sind vom Besitzer offen:

| Nummer | Was | Plan |
|---|---|---|
| PR #1145 (Original) | Webserver (Schritt 1) | Eingereicht. Auf Antwort der Maintainer warten |
| PR #1123 (Original) | Webanmeldung, erste Fassung | Titel und Beschreibung ersetzen, Zweig `web-login` neu bauen (Abschnitt 4, Schritt 2), danach Hinweis „Depends on #1145“ |
| PR #1124 (Original) | Update-Passwort für die Firmware | Mit Kommentar schließen: Text `upstream-texte/comment-1124-close.md` |
| Issue #1128 (Original) | Frage der Maintainer zu HTTPS | Kommentar `upstream-texte/comment-1128.md` (mit Übersicht der Reihe, nennt #1145). Postet der Besitzer selbst |

## 1. Warum Claude das nicht selbst einreichen kann

* Die Claude-Session ist auf die beiden Forks beschränkt (`st03psn/HeishaMon`, `st03psn/heishamon-homeassistant`). Das Original lässt sich nicht einbinden: Der Name `heishamon/HeishaMon` kollidiert mit dem Fork-Namen.
* Eine Zusatz-Session mit dem Original als Quelle bekam von GitHub `403 Resource not accessible by integration`.
* Die Session darf auch keine Tags pushen (`403`).
* Eine Zusatz-Session mit dem **Fork** als Quelle (so wie bei einem früheren PR #434, den der Besitzer aus Claude heraus geöffnet hat) wäre ein dritter Weg. Ungetestet.
* Zwei Zusatz-Sessions von heute (Titel „Submit upstream PRs to heishamon/HeishaMon“ und „Submit upstream PR to heishamon-homeassistant“) sind noch offen und können archiviert werden.

* **Ausnahme:** Eine Claude-Sitzung auf dem PC des Besitzers nutzt dessen `gh`-Anmeldung und kann damit beim Original einreichen (so entstand #1145). Nur nach ausdrücklichem „einreichen“ des Besitzers; Kommentare postet der Besitzer weiter selbst.

**Deshalb bereitet Claude die Zweige und Texte vor, und der Besitzer klickt.** Zwei Wege:

**A. Weboberfläche** (einfach):

1. Vergleichs-Link öffnen: `https://github.com/heishamon/HeishaMon/compare/main...st03psn:<zweig>?expand=1`
2. Zeigt GitHub „Can’t automatically merge“ oder mehr Commits als geplant, **nicht** einreichen, sondern in der Session melden.
3. Titel und Beschreibung aus der passenden Datei in `docs/upstream-texte/` einfügen (Titel und Zweig stehen in den ersten Zeilen der Datei, der Text darunter).
4. Für die Integration entsprechend mit `https://github.com/kamaradclimber/heishamon-homeassistant/compare/main...st03psn:<zweig>?expand=1`.

**B. Lokal mit `gh`:**

```bash
gh pr create --repo heishamon/HeishaMon --base main --head st03psn:upstream-webserver \
  --title "Webserver: read all headers before handling a request" --body-file text.md
```

(`text.md` ist die Textdatei ohne die Kopfzeilen `Title`/`Branch`.)

## 2. Regeln für alles, was hinausgeht

1. **Kleine PRs, nacheinander.** Ein PR je Thema (Abschnitt 4 und 5), jeweils erst nach der Antwort der Maintainer auf den vorigen, nicht alle auf einmal.
2. **Kurze, genaue Texte auf Englisch**, im Stil der Dateien in `docs/upstream-texte/`: was ändert sich, Verhalten, Tests, wo getestet (ehrlich: ESP8266 nur gebaut, ESP32-S3 getestet).
3. **Keine Fork-Dinge:** nichts aus `docs/`, keine 6 Test-Commits auf `main` (5 „TEST ONLY“, 1 „Fork only“), nichts zu Fork-Releases (#26, Abschnitt „Releases of this fork“ im README), keine Verweise auf `st03psn` im Code oder in der Doku, keine persönlichen Daten. Verweise auf `st03psn` gibt es heute schon an diesen Stellen und sie müssen beim Bau des Zweigs entfernt oder ersetzt werden: `HeishaMon/htmlcode.h` (zwei Detail-Links auf `github.com/st03psn/HeishaMon`), `.github/workflows/main.yml` (eine Fehlermeldung), `MQTT-Topics.md` (Beispielversion `4.4.1-st03psn.2`), `tests/f2/test_f2.cpp` und `tests/webauth/run_tests.py` (Testdaten).
4. **Jeder PR muss für sich bauen** und seine Tests mitbringen (die Tests unter `tests/…` und der Eintrag in `.github/workflows/main.yml`). Die CI des Originals kann abweichen; vor dem Einreichen prüfen, ob die Test-Schritte dort passen.
5. **Die Basis des Originals prüfen.** Die bisherigen Zweige hängen am Stand `e2b065e` (Original-`main` mit den Binärdateien der Version 4.4.1). Ob das Original inzwischen weiter ist, sieht man nur im Vergleichs-Link. Der Besitzer nennt in der Session den aktuellen `main`-Stand des Originals (Commit-ID von der GitHub-Seite).
6. **Texte aktuell halten:** Die vorbereiteten Texte beschreiben den Stand der Zweige. Ändert sich ein Zweig, ändert sich der Text.

## 3. Quelle: was im Fork liegt

Die fertigen Funktionen sind als einzelne Squash-Commits in `develop` des Forks (siehe [FORK-STAND.md](FORK-STAND.md), Abschnitt 3). Daraus werden Zweige fürs Original gebaut.

**Vorhandene Zweige im Fork (alle auf Original-Stand `e2b065e`):**

| Zweig | Commit | Inhalt | Zustand |
|---|---|---|---|
| `upstream-webserver` | `dd65273` | Webserver entscheidet vor der Bearbeitung (entspricht #19) | **Eingereicht als #1145.** Inhalt gleich dem Squash-Commit #19 (am 02.12. verglichen) |
| `web-login` | `ad4e37b` | Webanmeldung (Kopf des PR #1123) | `webauth` entspricht dem Stand nach #22 (Sperre enthalten; am 04.12. verglichen). Oberfläche: eigene Seite /security. Die Verlagerung in den Reiter System (#28) steckt seit dem Neubau im Commit von `upstream-https`. Text und Titel von #1123 trotzdem noch anpassen (Schritt 2) |
| `upstream-https` | `2f0a860` | HTTPS (#24, #25, #27, #28 ohne Fork-Teile) | **Neu gebaut am 04.12.2026** als ein Commit auf `web-login` (`ad4e37b`, Kopf von #1123) und #1145. Enthält auch die Verlagerung von Webanmeldung und HTTPS direkt in den Reiter System (#28). Restunterschied zu `develop` (`7a1a2e4`) nur: Installer-Befehle, Startseite (#18), Hotspot (#22 Teil A), Vorlaufgrenze (#23), Fork-Releases (#26). „Details“-Links zeigen auf `heishamon/HeishaMon`. Alter Stand war `bd484c4` |

**Neu zu bauen** (es gibt noch keinen Zweig): Einrichtungs-WLAN (#22 Teil A), Vorlaufgrenze (#23), Zugangsstatus (#29), Schnittstelle zu HA (#30).

## 4. Firmware: Reihenfolge der PRs ans Original

**Zusammenhang sichtbar machen:** Jeder PR der Sicherheitsreihe (Schritte 1, 2, 3, 5, 6) beginnt mit dem Abschnitt „Part of a series: securing the web interface, up to HTTPS on the ESP32-S3“: Ziel, Liste aller Schritte, welcher dieser ist; noch nicht eingereichte als „planned“. Vorlage: Kopf von `upstream-texte/pr-webserver.md`. Bekommt ein Schritt eine Nummer, wird sie in den offenen PRs der Reihe nachgetragen (Besitzer). Die Vorlaufgrenze (Schritt 4) gehört nicht zur Reihe und läuft getrennt.

Jeder Schritt ist ein Zweig, der auf dem vorigen aufbaut („gestapelt“); beim Einreichen immer den Vorgänger zuerst. Der Zweigname ist ein Vorschlag.

| Schritt | Zweig | Inhalt (Quelle im Fork) | Hängt ab von | Text |
|---|---|---|---|---|
| 1 | `upstream-webserver` | Webserver (#19) | – | `pr-webserver.md` – **eingereicht: #1145** |
| 2 | `upstream-login` (der Zweig `web-login` wird ersetzt, PR #1123 zeigt darauf) | Webanmeldung (#20, #21, Sperre aus #22, Abschnitt im Reiter System aus #25/#28) | 1 | `pr-1123-body.md` |
| 3 | `upstream-hotspot` | Einrichtungs-WLAN nur auf Knopfdruck (#22 Teil A) | 2 (teilt `webauth`) | neu zu schreiben |
| 4 | `upstream-flowlimit` | Vorlaufgrenze je Heizfläche (#23) | 1 | neu zu schreiben |
| 5 | `upstream-https` | HTTPS nur ESP32-S3 (#24, #25, #27, #28) | 2 | Zweig neu gebaut (`2f0a860`). Frage in Issue #1128 zuerst klären; `comment-1128.md` passt zum Zweig. **Wird #1123 neu gebaut (Schritt 2), muss `upstream-https` danach erneut darauf gesetzt werden** |
| 6 | `upstream-access-state` | Zugangsstatus per MQTT (#29) | 2, 5 | neu zu schreiben |
| 7 | `upstream-ha-interface` | Selbstauskunft, Befehlsbündel, Grundsicherung (#30) | 6 (gleiche Dateien) | neu zu schreiben |

**Wie ein Zweig gebaut wird** (Vorschlag für die nächste Session):

1. Vom Vorgängerzweig (bzw. vom Original-`main` für Schritt 1) einen neuen Zweig anlegen.
2. Die Änderungen des Squash-Commits aus `develop` darauf anwenden (`git cherry-pick -x <commit>`; bei Konflikten von Hand lösen) und **alles Fork-Spezifische entfernen** (Regel 3 oben).
3. `README.md`, `MQTT-Topics.md`, `AGENTS.md` nur so weit anfassen, wie das Thema es braucht; die Fork-Abschnitte weglassen.
4. Alle Host-Tests und beide Board-Builds in der CI des Forks laufen lassen (ein Entwurfs-PR im Fork gegen den Vorgängerzweig reicht).
5. Den Vergleichs-Link zum Original ansehen (Abschnitt 1, Weg A).
6. Text schreiben oder aktualisieren, Besitzer einreichen lassen.

Nicht ans Original: #26 (Fork-Releases), die 6 Test-Commits auf `main`, der Ordner `docs/`.

## 5. Integration: Reihenfolge der PRs

Quelle ist `main` des Integrations-Forks (PR-Nummern dort). Das Original steht nach dem Stand der ersten Arbeit auf Version 2.15.0 (Fork-PR #2 hat das eingearbeitet); der Zweig `upstream-api-key-https` im Integrations-Fork hängt auf `af2376d` (Original-`main` zu dem Zeitpunkt).

| Schritt | Inhalt (Fork-PRs) | Hängt ab von | Anmerkung |
|---|---|---|---|
| 1 | Betriebszustand, Verdichterläufe, Hub, Meldung „Befehl nicht übernommen“, Diagnose (#2, Teil 2) | – | Ohne den Abgleich mit Version 2.15.0 (Teil 1 von #2), der für das Original nicht gebraucht wird. |
| 2 | Einstellungen ohne Wirkung ablehnen (#3, #10) | 1 | Regeln nur für die M-Serie. |
| 3 | Änderungsjournal (#4) und lesbare Namen/Werte (#11) | 1 | |
| 4 | Entitäten ohne Wirkung ausblenden (#6) | 2 | |
| 5 | Übersetzung aller Entitätsnamen (#5), dann deutsche Namen (#7, #8, #9) | – | Entity-IDs ändern sich nicht. |
| 6 | API-Schlüssel und HTTPS mit Fingerabdruck (#12, #14) = Zweig `upstream-api-key-https` | Firmware Schritt 2 (und 5) | Vorhandener Zweig, Text `pr-integration.md`. Erst nach dem Firmware-Login. |
| 7 | Reparaturhinweise aus dem Zugangsstatus (#16) | 6, Firmware Schritt 6 | |
| 8 | Quelle des Firmware-Updates wählbar (#15) | – | Im Original wäre der Standard `original`, nicht `fork`. Nur einreichen, wenn die Maintainer es wollen. |
| 9 | Regelmodule (Schritt I4, noch in Arbeit) | | Erst nach dem Fork-Test. Eigenes Thema, nicht einreichen, bevor es live läuft. |

Die vorhandenen Zweige im Integrations-Fork `aquarea-parity-pr`, `parity-topics`, `shorter-entity-names`, `v4-readbacks-and-commands`, `cop-debounce` stammen aus früheren Arbeiten und sind nicht Teil dieses Plans. Vor dem Anfassen mit dem Besitzer klären, was davon schon oben ist.

## 6. Checkliste je PR

- [ ] CI des Zweigs im Fork grün (Firmware: beide Boards + Host-Tests; Integration: pytest, hassfest, HACS)
- [ ] Vergleichs-Link zeigt nur die geplanten Commits und keinen Konflikt
- [ ] Keine Fork-Dateien, keine persönlichen Daten, keine `st03psn`-Verweise
- [ ] Text aktuell, kurz, englisch, ehrlich zu dem, was getestet ist
- [ ] Vorgänger-PR eingereicht (und besser: schon beantwortet)
- [ ] Der Besitzer hat „einreichen“ gesagt
