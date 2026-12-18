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
- [ ] ARGB-Vollbildfenster, borderless, always-on-top, skip-taskbar, sticky
- [ ] XShape-Input-Region (Click-Through), dynamisch aktualisiert
- [ ] Dirty-Rect-Blitting (XPutImage)
- [ ] Globaler Mauszeiger per XQueryPointer-Polling
- [ ] _NET_WORKAREA → Boden über der Taskleiste
- [ ] Compositor-Check + Warnung
- [ ] Chat-Fenster mit XIM/UTF-8-Eingabe
- [ ] Wayland: Läuft via XWayland (Doku der Einschränkungen)
- [?] Windows-Backend (Layered Window, UpdateLayeredWindow) – best effort

### M2 – Figur
- [ ] Skelett (Becken, Torso, Hals, Kopf, 2×Arm(3), 2×Bein(3))
- [ ] Spring-Dynamik für alle Gelenke
- [ ] Posen: stand, sit, sit_floor, lie, sleep, crouch, hug_self, arms_up, point, think …
- [ ] Prozedurales Laufen/Rennen, Springen
- [ ] One-Shot-Animationen: wave, dance, stretch, yawn, clap, nod, shake_head, laugh, bow
- [ ] Gesicht: Augen (folgen Maus), Blinzeln, Brauen, Mund (Sprechen), Rotwerden
- [ ] Emotes
- [ ] Haare/Schal mit Verlet-Physik
- [ ] Outfit-System: top, bottom, shoes, hat, hair, glasses, accessory
- [ ] Kleidung verformt sich mit den Knochen (Röhren-Outlines, Knickfalten)
- [ ] Rock-Deformation

### M3 – Props & Zeichen-API
- [ ] Draw-Listen (rect, rrect, circle, ellipse, line, poly, curve, text, arc)
- [ ] Füllungen: Farbe, Verlauf, Muster (stripes/dots/checks)
- [ ] Anker (seat, lie, top, hold)
- [ ] Layer back/mid/front
- [ ] USE sit/lie/hold/cover/stand_on, DROP, GETUP
- [ ] Limits (max Ops/Props), Validierung

### M4 – LLM
- [ ] JSON-Parser (Ollama-Antworten)
- [ ] HTTP-Client (chunked, Streaming)
- [ ] `--server`, `--model <name|list>`
- [ ] System-Prompt mit Syntax-Erklärung (+ Beispiele)
- [ ] Event-Aggregation + Zustands-Snapshot
- [ ] Zeilen-Streaming → Befehle, `<think>`-Filter, Code-Fence-Filter
- [ ] Verlauf kürzen
- [ ] WAKE (selbstbestimmte Meldungen)
- [ ] Fehlerbehandlung / Reconnect / Statusanzeige

### M5 – Interaktion
- [ ] Hit-Testing pro Körperteil
- [ ] Anklicken (Anstupsen), Streicheln (Hover-Hin-und-Her am Kopf), Ziehen (Tragen)
- [ ] Doppelklick/Rechtsklick → Chat/Menü
- [ ] Sprechblase + Denkblase
- [ ] Mauszeiger-Nähe

### M6 – Politur
- [ ] Mock-Ollama-Server für Tests
- [ ] Screenshot-Regressionstests
- [ ] Mehrere Monitore
- [ ] Clipboard (Ctrl+V) im Chatfeld
- [ ] Globaler Hotkey zum Öffnen des Chats
- [ ] Konfigurationsdatei
- [ ] Prop-FX (wackeln, schweben)

## Offene Fragen / Risiken

* GNOME/Wayland: `XQueryPointer` liefert nur Positionen über XWayland-Fenstern → Maus-Nähe dort eingeschränkt.
* Ohne Compositor (z. B. nacktes Xvfb) ist ARGB-Transparenz nicht möglich.
* Push nach GitHub: Claude-App muss für das Repo installiert sein (sonst nur lokale Commits).
