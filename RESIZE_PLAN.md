# Resize Implementation Plan - 5 Richtungen

## Ziel
Fenster-Resize in 5 Richtungen implementieren:
1. **Left** (Links)
2. **Right** (Rechts)
3. **Bottom** (Unten)
4. **Bottom-Right** (Rechts+Unten, diagonal)
5. **Bottom-Left** (Links+Unten, diagonal)

**Deckt ab:** 95% aller Use-Cases

---

## Phase 1: Datenstrukturen

### 1.1 Resize-Mode Enum (window.h)

```c
/* Resize modes */
typedef enum {
    RESIZE_NONE = 0,
    RESIZE_LEFT,
    RESIZE_RIGHT,
    RESIZE_BOTTOM,
    RESIZE_BOTTOM_RIGHT,
    RESIZE_BOTTOM_LEFT
} ResizeMode;
```

### 1.2 Resize-State in wm.c

```c
/* Globale Variablen für Resize */
static ResizeMode resize_mode = RESIZE_NONE;
static ManagedWindow *resize_window = NULL;
static int resize_start_x, resize_start_y;
static int resize_original_x, resize_original_y;
static int resize_original_width, resize_original_height;
```

---

## Phase 2: Zone Detection (window.c)

### 2.1 Neue Funktion: `window_get_resize_zone()`

**Zweck:** Erkennt in welcher Resize-Zone sich die Maus befindet

**Signature:**
```c
ResizeMode window_get_resize_zone(ManagedWindow *win, int mouse_x, int mouse_y);
```

**Logik:**
```
Konstanten:
  HANDLE_SIZE = 16px  (Eckengröße)
  EDGE_SIZE = 6px     (Kantengröße)

Berechne relative Position:
  rel_x = mouse_x - win->x
  rel_y = mouse_y - win->y

Prüfe in dieser Reihenfolge (Ecken vor Kanten!):

1. Bottom-Right Corner?
   if (rel_x >= width - HANDLE_SIZE &&
       rel_y >= height - HANDLE_SIZE)
       → RESIZE_BOTTOM_RIGHT

2. Bottom-Left Corner?
   if (rel_x <= HANDLE_SIZE &&
       rel_y >= height - HANDLE_SIZE)
       → RESIZE_BOTTOM_LEFT

3. Bottom Edge? (zwischen Ecken)
   if (rel_y >= height - EDGE_SIZE &&
       rel_x > HANDLE_SIZE &&
       rel_x < width - HANDLE_SIZE)
       → RESIZE_BOTTOM

4. Left Edge? (ohne Ecken, ohne Titlebar)
   if (rel_x <= EDGE_SIZE &&
       rel_y > TITLEBAR_HEIGHT &&
       rel_y < height - HANDLE_SIZE)
       → RESIZE_LEFT

5. Right Edge? (ohne Ecken, ohne Titlebar)
   if (rel_x >= width - EDGE_SIZE &&
       rel_y > TITLEBAR_HEIGHT &&
       rel_y < height - HANDLE_SIZE)
       → RESIZE_RIGHT

6. Sonst:
   → RESIZE_NONE
```

**Wichtig:**
- Titlebar ausschließen bei Left/Right (y > TITLEBAR_HEIGHT)
- Ecken vor Kanten prüfen (sonst überlappen sie)
- Ecken excludieren bei Kanten-Prüfung

---

## Phase 3: Event-Handling (wm.c)

### 3.1 ButtonPress - Resize starten

**In `handle_button_press()`:**

```
Nach window_focus(win):

1. Prüfe ob Click auf Resize-Zone:
   ResizeMode mode = window_get_resize_zone(win, ev->x, ev->y);

2. Wenn mode != RESIZE_NONE:
   a. resize_mode = mode speichern
   b. resize_window = win speichern
   c. resize_start_x = ev->x_root speichern
   d. resize_start_y = ev->y_root speichern
   e. resize_original_x = win->x speichern
   f. resize_original_y = win->y speichern
   g. resize_original_width = win->width speichern
   h. resize_original_height = win->height speichern
   i. Log: "Started resize mode: %d"
   j. return (nicht weiter zum Drag!)

3. Sonst: Normal (Close-Button, Titlebar-Drag, etc.)
```

### 3.2 MotionNotify - Resize durchführen

**In `handle_motion_notify()`:**

```
Wenn resize_mode != RESIZE_NONE:

1. Berechne Delta:
   int dx = ev->x_root - resize_start_x;
   int dy = ev->y_root - resize_start_y;

2. Berechne neue Geometrie je nach Mode:

   RESIZE_RIGHT:
     new_x = original_x
     new_y = original_y
     new_width = original_width + dx
     new_height = original_height

   RESIZE_LEFT:
     new_x = original_x + dx
     new_y = original_y
     new_width = original_width - dx
     new_height = original_height

   RESIZE_BOTTOM:
     new_x = original_x
     new_y = original_y
     new_width = original_width
     new_height = original_height + dy

   RESIZE_BOTTOM_RIGHT:
     new_x = original_x
     new_y = original_y
     new_width = original_width + dx
     new_height = original_height + dy

   RESIZE_BOTTOM_LEFT:
     new_x = original_x + dx
     new_y = original_y
     new_width = original_width - dx
     new_height = original_height + dy

3. Min/Max Constraints:
   if (new_width < MIN_WINDOW_WIDTH) new_width = MIN_WINDOW_WIDTH
   if (new_height < MIN_WINDOW_HEIGHT) new_height = MIN_WINDOW_HEIGHT

   MIN_WINDOW_WIDTH = 200
   MIN_WINDOW_HEIGHT = 100 + TITLEBAR_HEIGHT

4. Bei Left/Bottom-Left: X-Position korrigieren wenn Min-Width erreicht
   if (mode == RESIZE_LEFT || mode == RESIZE_BOTTOM_LEFT):
     if (new_width == MIN_WINDOW_WIDTH):
       new_x = original_x + original_width - MIN_WINDOW_WIDTH

5. Resize ausführen:
   window_resize(resize_window, new_x, new_y, new_width, new_height)

6. Return (nicht zum normalen Drag!)

Sonst:
  Normal (Drag-Handling bleibt wie bisher)
```

### 3.3 ButtonRelease - Resize beenden

**In `handle_button_release()`:**

```
Wenn resize_mode != RESIZE_NONE:
  Log: "Resize ended"
  resize_mode = RESIZE_NONE
  resize_window = NULL
  return

Sonst:
  Normal (Drag-End bleibt wie bisher)
```

---

## Phase 4: Window Resize Function (window.c)

### 4.1 Neue Funktion: `window_resize()`

**Signature:**
```c
void window_resize(ManagedWindow *win, int new_x, int new_y, int new_width, int new_height);
```

**Implementierung:**

```
1. Update internal state:
   win->x = new_x
   win->y = new_y
   win->width = new_width
   win->height = new_height (total mit Titlebar!)

2. Move Frame window:
   XMoveWindow(display, win->frame_window, new_x, new_y)

3. Resize Frame window:
   XResizeWindow(display, win->frame_window, new_width, new_height)

4. Resize Client window (ohne Titlebar!):
   int client_height = new_height - TITLEBAR_HEIGHT
   XResizeWindow(display, win->client_window, new_width, client_height)

5. Redraw Titlebar (weil Breite ändert sich):
   ui_draw_titlebar(win)

6. Flush:
   XFlush(display)
```

**Wichtig:**
- Frame = komplette Höhe (mit Titlebar)
- Client = Höhe - TITLEBAR_HEIGHT
- Bei Left/Bottom-Left: Auch Position ändern!

---

## Phase 5: Visual Feedback (Optional, später)

### 5.1 Cursor ändern je nach Zone

**In `handle_motion_notify()` - wenn NICHT dragging/resizing:**

```c
// Prüfe ob Maus über Resize-Zone ist
ManagedWindow *win = window_at_position(ev->x_root, ev->y_root);
if (win) {
    ResizeMode mode = window_get_resize_zone(win, ev->x, ev->y);

    switch (mode) {
        case RESIZE_LEFT:
        case RESIZE_RIGHT:
            // Cursor: ↔ (horizontal resize)
            break;
        case RESIZE_BOTTOM:
            // Cursor: ↕ (vertical resize)
            break;
        case RESIZE_BOTTOM_RIGHT:
            // Cursor: ↘ (diagonal resize)
            break;
        case RESIZE_BOTTOM_LEFT:
            // Cursor: ↙ (diagonal resize)
            break;
        default:
            // Cursor: normal
            break;
    }
}
```

**Später implementieren** - erst Funktion testen!

### 5.2 Resize-Handles zeichnen (Optional)

**In `ui_draw_titlebar()` oder neue Funktion:**

- Zeichne kleine Rechtecke/Linien in den Ecken
- Nur wenn `DebugResizeZones = true`
- Hilft beim Verstehen wo die Zonen sind

**Auch später!**

---

## Phase 6: Code-Änderungen Übersicht

### window.h
```c
+ ResizeMode enum hinzufügen
+ ResizeMode window_get_resize_zone(ManagedWindow *win, int x, int y);
+ void window_resize(ManagedWindow *win, int x, int y, int w, int h);
```

### window.c
```c
+ #define HANDLE_SIZE 16
+ #define EDGE_SIZE 6
+ #define MIN_WINDOW_WIDTH 200
+ #define MIN_WINDOW_HEIGHT (100 + TITLEBAR_HEIGHT)

+ ResizeMode window_get_resize_zone(...) implementieren
+ void window_resize(...) implementieren
```

### wm.c
```c
+ #include "window.h" (für ResizeMode)

+ static ResizeMode resize_mode = RESIZE_NONE;
+ static ManagedWindow *resize_window = NULL;
+ static int resize_start_x, resize_start_y;
+ static int resize_original_x, resize_original_y;
+ static int resize_original_width, resize_original_height;

In handle_button_press():
  + Nach window_focus(): Resize-Zone prüfen
  + Wenn Resize-Zone: resize_* Variablen setzen, return

In handle_motion_notify():
  + Am Anfang: if (resize_mode != RESIZE_NONE) { resize_logic }
  + Sonst: normales Drag wie bisher

In handle_button_release():
  + Am Anfang: if (resize_mode != RESIZE_NONE) { reset, return }
  + Sonst: normales Drag-End
```

---

## Phase 7: Implementierungs-Reihenfolge

### Schritt 1: Datenstrukturen
1. ResizeMode enum in window.h
2. Globale Variablen in wm.c
3. Konstanten in window.c

### Schritt 2: Zone Detection
1. window_get_resize_zone() in window.c implementieren
2. Funktion-Deklaration in window.h

### Schritt 3: Resize Function
1. window_resize() in window.c implementieren
2. Funktion-Deklaration in window.h

### Schritt 4: Event-Handling
1. handle_button_press() erweitern
2. handle_motion_notify() erweitern
3. handle_button_release() erweitern

### Schritt 5: Testen
1. make clean && make
2. Starte WM
3. Teste jede der 5 Richtungen einzeln

### Schritt 6: Bugfixes
1. Min-Width/Height edge cases
2. Left/Bottom-Left position correction
3. Fenster außerhalb Screen verhindern

### Schritt 7: Polish (Optional)
1. Cursor ändern
2. Resize-Handles zeichnen

---

## Phase 8: Test-Plan

### Test 1: Bottom-Right (häufigste)
```
1. Starte xterm
2. Bewege Maus in Bottom-Right Ecke (16x16 Pixel)
3. Klick + Drag nach rechts-unten
4. Erwarte: Fenster wird größer (beide Dimensionen)
5. Klick + Drag nach links-oben
6. Erwarte: Fenster wird kleiner (beide Dimensionen)
```

### Test 2: Bottom-Left
```
1. Bewege Maus in Bottom-Left Ecke
2. Drag nach links-unten
3. Erwarte: Fenster wird breiter (nach links!), höher
4. Erwarte: Linke Kante bewegt sich, rechte bleibt fix
```

### Test 3: Right Edge
```
1. Bewege Maus an rechte Kante (6px breit)
2. Drag nach rechts
3. Erwarte: Nur Breite ändert sich, Höhe bleibt
```

### Test 4: Left Edge
```
1. Bewege Maus an linke Kante
2. Drag nach links
3. Erwarte: Breiter (nach links), linke Kante bewegt sich
```

### Test 5: Bottom Edge
```
1. Bewege Maus an untere Kante (zwischen Ecken!)
2. Drag nach unten
3. Erwarte: Nur Höhe ändert sich, Breite bleibt
```

### Test 6: Minimum Size
```
1. Resize sehr klein
2. Erwarte: Stoppt bei MIN_WIDTH/MIN_HEIGHT
3. Fenster bleibt bedienbar
```

### Test 7: Firefox
```
1. Starte Firefox
2. Teste alle 5 Resize-Richtungen
3. Erwarte: Firefox reagiert auf neue Größe
```

### Test 8: Mehrere Fenster
```
1. Starte 2 xterms
2. Resize beide abwechselnd
3. Erwarte: Kein Konflikt, jedes unabhängig
```

---

## Phase 9: Bekannte Edge-Cases

### Edge-Case 1: Left/Bottom-Left bei Min-Width
**Problem:** Position springt zurück wenn Min-Width erreicht
**Lösung:** X-Position korrigieren basierend auf Original-Position

### Edge-Case 2: Resize außerhalb Screen
**Problem:** Fenster kann über Screen-Rand resized werden
**Lösung:** Clamp new_width/new_height an Screen-Grenzen

### Edge-Case 3: Titlebar vs. Left/Right Edge
**Problem:** Top Teil der Left/Right Edge überlappen mit Titlebar
**Lösung:** Left/Right nur ab `y > TITLEBAR_HEIGHT` aktiv

### Edge-Case 4: Ecken vs. Kanten Priorität
**Problem:** Corner und Edge überlappen in bestimmten Bereichen
**Lösung:** Ecken ZUERST prüfen (in window_get_resize_zone)

### Edge-Case 5: Resize während Drag
**Problem:** User klickt auf Titlebar, dann bewegt sich Maus über Resize-Zone
**Lösung:** Einmal Drag gestartet, bleibt es Drag (nicht mid-action wechseln)

---

## Phase 10: Kritische Punkte - NICHT VERGESSEN!

### ❗ Zone-Prüfung Reihenfolge
```
1. Ecken (BR, BL)  ← ZUERST!
2. Kanten (B, L, R)
3. Sonst: NONE

Warum? Ecken haben Priorität über Kanten!
```

### ❗ Client vs. Frame Resize
```
Frame Height = new_height (total)
Client Height = new_height - TITLEBAR_HEIGHT

BEIDE müssen resized werden!
XResizeWindow(frame_window, new_width, new_height)
XResizeWindow(client_window, new_width, new_height - TITLEBAR_HEIGHT)
```

### ❗ Left/Bottom-Left Position
```
Bei LEFT-Resize ändert sich auch X-Position!

new_width = original_width - dx
new_x = original_x + dx

Beide zusammen = linke Kante bewegt sich, rechte bleibt!
```

### ❗ Minimum Constraints
```
IMMER prüfen:
if (new_width < MIN_WINDOW_WIDTH) new_width = MIN_WINDOW_WIDTH
if (new_height < MIN_WINDOW_HEIGHT) new_height = MIN_WINDOW_HEIGHT

Sonst: Fenster kann unsichtbar klein werden!
```

### ❗ Resize vs. Drag Konflikt
```
In handle_button_press():
  if (resize_zone != RESIZE_NONE) {
    // Start resize
    return;  ← WICHTIG! Kein Drag starten!
  }

  if (y < TITLEBAR_HEIGHT) {
    // Start drag
  }
```

---

## Phase 11: Performance-Optimierungen (Optional, später)

### 11.1 Resize nur auf ButtonRelease finalisieren
- Während Drag: Nur Outline zeichnen
- Bei Release: Echtes Resize
- Spart X11 Calls

### 11.2 Motion Event Compression
- Bereits implementiert für Drag
- Gilt auch für Resize
- `XCheckTypedEvent()` nutzen

---

## Geschätzte Komplexität

**Neue/Geänderte Zeilen:**
- window.h: +10 Zeilen
- window.c: +100 Zeilen (2 neue Funktionen + Konstanten)
- wm.c: +80 Zeilen (Erweiterungen in 3 Event-Handlern)

**Total: ~190 neue Zeilen Code**

**Implementierungs-Zeit:** ~1-2 Stunden mit Tests

**Schwierigkeitsgrad:** ⭐⭐ Mittel
- Konzept ist klar
- Viel if/else aber straight-forward
- Edge-Cases müssen bedacht werden

---

## Nächster Schritt

**Bereit für Implementierung!**

In der nächsten Session:
1. Phase 1-4 implementieren
2. Kompilieren + Testen
3. Bugfixes
4. Fertig! 🎉
