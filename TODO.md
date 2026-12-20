# TODO – AI Desktop Roommate

Legende: `[x]` fertig · `[~]` in Arbeit / teilweise · `[ ]` offen · `[?]` Idee / unsicher

## Architektur (Überblick)

```
 ┌────────────┐  Events (Text)   ┌──────────────┐   HTTP/NDJSON   ┌────────┐
 │ interact.c │ ───────────────▶ │   llm.c      │ ──────────────▶ │ ollama │
 │ (Maus,Chat)│                  │ (Thread)     │ ◀────────────── │        │
 └─────▲──────┘                  └──────┬───────┘   Token-Stream  └────────┘
       │ pev                            │ Zeilen
 ┌─────┴──────┐   cmd-Queue      ┌──────▼───────┐
 │ platform_* │ ◀──────────────  │  cmdparse.c  │  (DSL → cmd, PROP-Blöcke → Draw-Listen)
 │ X11 / Win  │                  └──────┬───────┘
 └─────▲──────┘                         │ cmd (Mutex-Queue)
       │ ARGB32 + Input-Shape    ┌──────▼───────┐   ┌──────────┐   ┌──────────┐
       └──────────────────────── │  director.c  │──▶│ figure.c │   │ props.c  │
              render.c ◀──────── │ (Skript-VM)  │   │ Skelett, │   │ drawlist │
                                 └──────────────┘   │ Outfit   │   │ + Anker  │
                                                    └──────────┘   └──────────┘
```

Wichtige Entscheidungen:

* **Keine libcurl**: eigener minimaler HTTP/1.1-Client (Sockets, chunked, NDJSON-Stream) → weniger Abhängigkeiten, portabel.
* **Cairo** für alle Vektorgrafiken (Flash-Look, Anti-Aliasing), **Xlib + XShape** für das Fenster. Kein XFixes/XRandR nötig.
* **Zeilenbasiertes DSL** statt JSON als LLM-Ausgabe: fehlertolerant (kleine Modelle), streambar (Figur handelt, während das Modell noch schreibt).
* Fenster: ein Vollbild-ARGB-Overlay mit **Input-Shape** (nur Figur/Props/Menü fangen Maus), plus ein separates kleines Chat-Fenster (bekommt Tastaturfokus).
* Plattform-Schicht (`platform.h`) abstrahiert Fenster/Events → Windows-Backend später möglich.
* Test ohne LLM: `--script datei.dsl`; Test ohne Display: `--screenshot out.png`.

## Meilensteine

### M0 – Grundgerüst
- [x] Repo-Struktur, Makefile, TODO.md, README
- [x] docs/PROTOCOL.md (Befehlssyntax)

### M1 – Fenster (Linux/X11)
- [x] ARGB-Vollbildfenster, borderless, always-on-top, skip-taskbar, sticky
- [x] XShape-Input-Region (Click-Through), dynamisch aktualisiert
- [x] Dirty-Rect-Blitting (XPutImage)
- [x] Globaler Mauszeiger per XQueryPointer-Polling
- [x] _NET_WORKAREA → Boden über der Taskleiste
- [x] Compositor-Check + Warnung
- [ ] Chat-Fenster mit XIM/UTF-8-Eingabe
- [x] Wayland: Läuft via XWayland (Doku der Einschränkungen)
- [?] Windows-Backend (Layered Window, UpdateLayeredWindow) – best effort

### M2 – Figur
- [x] Skelett (Becken, Torso, Hals, Kopf, 2×Arm(3), 2×Bein(3))
- [x] Spring-Dynamik für alle Gelenke
- [x] Posen: stand, sit, sit_floor, lie, sleep, crouch, hug_self, arms_up, point, think …
- [x] Prozedurales Laufen/Rennen, Springen
- [x] One-Shot-Animationen: wave, dance, stretch, yawn, clap, nod, shake_head, laugh, bow
- [x] Gesicht: Augen (folgen Maus), Blinzeln, Brauen, Mund (Sprechen), Rotwerden
- [x] Emotes
- [x] Haare/Schal mit Verlet-Physik
- [x] Outfit-System: top, bottom, shoes, hat, hair, glasses, accessory
- [x] Kleidung verformt sich mit den Knochen (Röhren-Outlines, Knickfalten)
- [x] Rock-Deformation

### M3 – Props & Zeichen-API
- [x] Draw-Listen (rect, rrect, circle, ellipse, line, poly, curve, text, arc)
- [x] Füllungen: Farbe, Verlauf, Muster (stripes/dots/checks)
- [x] Anker (seat, lie, top, hold)
- [x] Layer back/mid/front
- [x] USE sit/lie/hold/cover/stand_on, DROP, GETUP
- [x] Limits (max Ops/Props), Validierung

### M4 – LLM
- [x] JSON-Parser (Ollama-Antworten)
- [x] HTTP-Client (chunked, Streaming)
- [x] `--server`, `--model <name|list>`
- [x] System-Prompt mit Syntax-Erklärung (+ Beispiele)
- [ ] Event-Aggregation + Zustands-Snapshot
- [x] Zeilen-Streaming → Befehle, `<think>`-Filter, Code-Fence-Filter
- [x] Verlauf kürzen
- [x] WAKE (selbstbestimmte Meldungen)
- [x] Fehlerbehandlung / Reconnect / Statusanzeige

### M5 – Interaktion
- [x] Hit-Testing pro Körperteil
- [x] Anklicken (Anstupsen), Streicheln (Hover-Hin-und-Her am Kopf), Ziehen (Tragen)
- [x] Doppelklick/Rechtsklick → Chat/Menü
- [x] Sprechblase + Denkblase
- [x] Mauszeiger-Nähe

### M6 – Politur
- [x] Mock-Ollama-Server für Tests
- [ ] Screenshot-Regressionstests
- [ ] Mehrere Monitore
- [x] Clipboard (Ctrl+V) im Chatfeld
- [ ] Globaler Hotkey zum Öffnen des Chats
- [ ] Konfigurationsdatei
- [ ] Prop-FX (wackeln, schweben)

- [x] Objekte: Tooltip (Name/Info), Verschieben per Maus, Rechtsklick-Menü (Info/Entfernen)
- [x] `--chat`/`--log`: Unterhaltung auf stdout
- [x] Figur: nahe/ferne Körperseite korrigiert (3/4-Ansicht)

## Offene Fragen / Risiken

* GNOME/Wayland: `XQueryPointer` liefert nur Positionen über XWayland-Fenstern → Maus-Nähe dort eingeschränkt.
* Ohne Compositor (z. B. nacktes Xvfb) ist ARGB-Transparenz nicht möglich.
* Push nach GitHub: Claude-App muss für das Repo installiert sein (sonst nur lokale Commits).
- [x] Multi-Monitor: --screen N|name|all|list, --screen-wall, Monitor-Layout im Prompt
