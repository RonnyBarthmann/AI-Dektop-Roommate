# Protokoll zwischen Programm und Sprachmodell

Die maßgebliche, dem Modell vorgelegte Fassung steht in `src/prompt.c`; dieses Dokument fasst sie zusammen.

## Programm → Modell

Pro Anfrage eine User-Nachricht:

```
[world]
  pose=sit emotion=happy x=70% facing=left using=chair(sit)
  wearing: hair=ponytail(#73452a) top=hoodie(#d95966) ...
  props: chair@70%[seat]
[events]
  petted head (5 strokes)
  user says: "Hallo!"
```

Ereignisse: `startup`, `user says: "..."`, `petted head|body (n strokes)`, `poked head|body|arm|leg`,
`picked up by the user`, `put down at x=NN%`, `clicked prop <name>`,
`the user moved your prop <name> from x=A% to x=B%`, `the user removed your prop <name>`, `the mouse pointer rests close to you`,
`idle <n>s`. Nutzereingaben werden sofort gesendet, andere Ereignisse gebündelt (Debounce ≈ 1 s).

## Modell → Programm (eine Zeile = ein Befehl)

| Befehl | Wirkung | blockiert |
|---|---|---|
| `SAY <text>` / `THINK <text>` | Sprech-/Denkblase | nein (wartet nur auf vorherige Blase) |
| `EMOTE <emotion>` | Gesichtsausdruck | nein |
| `POSE <pose>` | Körperhaltung | nein |
| `ANIM <name> [n]` | Animation | ja |
| `WALK <ziel> [run]` | gehen: left/right/center/mouse/0-100/Propname | ja |
| `JUMP` | hüpfen | ja |
| `FACE`, `LOOK` | Blickrichtung | nein |
| `WAIT <s>` | warten | ja |
| `WEAR <slot> <stil> [farbe] [farbe2]`, `COLOR <slot> <farbe>` | Kleidung | nein |
| `PROP <name> [at=%] [scale=f]` … `END` | Objekt definieren | nein |
| `PLACE`, `REMOVE` | Objekt bewegen/löschen | nein |
| `USE <prop> sit|lie|sleep|stand_on|hold|cover|look` | mit Objekt interagieren (`look`: hingehen und betrachten) | ja |
| `DROP`, `GETUP` | loslassen / aufstehen | nein |
| `WAKE <s>` | gewünschte Zeit bis zum nächsten Eigenimpuls | nein |

Wenn eine neue Antwort beginnt, werden noch nicht gestartete Befehle der alten verworfen.

## Zeichen-API für Objekte

Koordinaten in Pixeln, Ursprung = Mitte der Unterkante, y nach oben. Befehle: `rect x y w h`, `circle cx cy r`,
`ellipse cx cy rx ry`, `line x1 y1 x2 y2`, `poly x y x y x y ...`, `curve` (quadratisch 6 / kubisch 8 Zahlen),
`arc cx cy r a0 a1`, `text x y "str" size=`. Attribute: `fill= stroke= sw= alpha= r= rot= lin=c1,c2[,winkel]
pattern=stripes|dots|checks|grid,farbe,größe`. Steuerzeilen: `layer back|front`, `anchor seat|lie|top|hold x y`,
`facing left|right`.

## Initiative ("Leben")

Modelle neigen zur Passivität, deshalb kommt die Initiative auch vom Programm: Nach jeder Antwort wartet das Programm
14–36 s (oder die per `WAKE` gewünschte Zeit) und sendet dann `idle <n>s ...` mit einer konkreten IDEE
(Fenster bauen und hinausschauen, Musik hören, lesen, Blumen betrachten ...) oder `random event: ...`
(Blume sprießt, Paket kommt, Ball rollt herein ...). Objekte, die noch nie benutzt wurden, stehen im Weltzustand als
`(never used yet)` und werden bevorzugt vorgeschlagen. Der System-Prompt verlangt, bei jedem Ereignis etwas Sichtbares
zu tun und fortlaufend die eigene Umgebung zu bauen. Die Kontextgröße wird nicht erzwungen (`--ctx` optional).
