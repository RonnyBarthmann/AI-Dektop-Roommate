# AI Desktop Roommate

Ein virtuelles **Desktop-Pet**, das von einem lokalen Sprachmodell (**Ollama**) gesteuert wird.
Eine gezeichnete 2D-Figur (Skelett mit Gliedmaßen, Kleidung die sich mitverformt, Mimik) läuft über den Desktop,
setzt sich auf Stühle, schläft im Bett, redet mit dir – alles entscheidet das Modell. Das Fenster ist transparent und
**click-through**: nur die Figur selbst und ihre Objekte fangen die Maus, alles dahinter bleibt bedienbar.

## Bauen

```sh
sudo apt install build-essential pkg-config libx11-dev libxext-dev libcairo2-dev   # Debian/Ubuntu
make
```

## Starten

```sh
./ai-desktop-roommate --server 192.168.1.20:11434 --model list      # verfügbare Modelle anzeigen
./ai-desktop-roommate --server 192.168.1.20:11434 --model llama3.1:8b
```

Weitere Optionen: `./ai-desktop-roommate --help` (u. a. `--lang en`, `--scale`, `--offline`, `--dump`).
`--chat` (oder `--log`) gibt die Unterhaltung im Terminal aus (`Ich: ...` / `Pet: ...` / `Pet (denkt): ...`).

**Bildschirme:** Standardmäßig lebt das Pet nur auf dem Hauptbildschirm. `--screen list` zeigt die erkannten Monitore,
`--screen 2` (Nummer) oder `--screen <Name>` wählt einen aus, `--screen all` bzw. `--screen-wall` spannt die Szene über alle
Monitore. Im Wall-Modus erklärt der Systemprompt dem LLM, welcher Prozentbereich zu welchem Monitor gehört.

## Bedienung

| Aktion | Wirkung |
|---|---|
| Mit der Maus über Kopf/Körper hin und her streichen | Streicheln (das Modell bekommt `petted head (n strokes)`) |
| Klick auf die Figur | Anstupsen (`poked head|body|arm|leg`) |
| Ziehen | Figur hochheben und woanders absetzen |
| Doppelklick | schwebendes Textfeld zum Reden (Enter senden, Esc schließen) |
| Rechtsklick | Menü (Chat, Anstupsen, Beenden) |
| Maus über ein Objekt | Tooltip mit Name, Nutzung, Position und Interaktionspunkten |
| Objekt ziehen | verschieben (es fällt auf den Boden; das Modell erfährt es) |
| Rechtsklick auf ein Objekt | Menü: Info anzeigen / Entfernen |
| Klick auf ein Objekt | `clicked prop <name>` |

## Wie es funktioniert

Das Programm schickt dem Modell Ereignisse und den Weltzustand; das Modell antwortet **nur mit Befehlen**, eine Zeile pro Befehl
(`SAY`, `WALK`, `POSE`, `ANIM`, `WEAR`, `USE`, ...). Eigene Objekte (Stuhl, Bett, Decke, Ball ...) definiert das Modell selbst
über eine kleine Vektor-Zeichensprache (`PROP ... rect/circle/poly/curve ... END`). Der System-Prompt erklärt dem Modell,
was es ist und welche Syntax gilt. Siehe [docs/PROTOCOL.md](docs/PROTOCOL.md).

Hinweis: Wenige Modelle halten sich perfekt an das Format; der Parser ist deshalb absichtlich tolerant (Aufzählungszeichen,
Anführungszeichen, `<think>`-Blöcke, Groß-/Kleinschreibung werden verkraftet). Gute Ergebnisse: Modelle ab ca. 7–8B Parametern.

## Plattformen

* **Linux / X11**: voll unterstützt (ARGB-Fenster + XShape-Eingaberegion).
* **KDE Plasma und GNOME unter Wayland**: läuft über XWayland. Fenster, Transparenz und Click-Through funktionieren;
  die globale Mausposition (Blickrichtung der Augen) ist unter Wayland nur über XWayland-Fenstern verfügbar.
* **Windows**: noch nicht implementiert (die Plattformschicht `src/platform.h` ist dafür vorbereitet).

Ein Compositing-Manager muss laufen (auf KDE/GNOME immer der Fall), sonst ist der Hintergrund schwarz.

## Entwickeln & Testen (ohne Display)

```sh
make test                                   # Parser-Tests + Headless-Rendering
tests/mock_ollama.py 11999 &                # Fake-Ollama
./ai-desktop-roommate --headless out.png --server 127.0.0.1:11999 --model mock --seconds 8 --snap-every 2
./ai-desktop-roommate --headless out.png --script tests/scene_cozy.dsl --seconds 8
```

Planung und Stand: [TODO.md](TODO.md).
