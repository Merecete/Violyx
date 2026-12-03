# KatieCAD – Kurzanleitung (Deutsch)

> English version: [USER_GUIDE.md](USER_GUIDE.md)

KatieCAD ist ein 2D-CAD mit Elektro-Erweiterung. Diese Anleitung zeigt, wo du die
Grundfunktionen findest. Sie ist als Auffrischung gedacht, wenn du das Programm
länger nicht benutzt hast oder zum ersten Mal siehst.

## Inhalt

1. [Starten](#1-starten)
2. [Das Fenster im Überblick](#2-das-fenster-im-überblick)
3. [Navigieren, Fangen, Befehlszeile](#3-navigieren-fangen-befehlszeile)
4. [Zeichnen und Bearbeiten](#4-zeichnen-und-bearbeiten)
5. [Projekte und Blätter](#5-projekte-und-blätter)
6. [Modell, Layout, Rahmen, Druck](#6-modell-layout-rahmen-druck)
7. [Blöcke und Attribute](#7-blöcke-und-attribute)
8. [Elektro: einen Schaltplan zeichnen](#8-elektro-einen-schaltplan-zeichnen)
9. [Dokumentation erzeugen](#9-dokumentation-erzeugen)
10. [Import und Export](#10-import-und-export)
11. [Tastenkürzel](#11-tastenkürzel)
12. [Tipps und häufige Fragen](#12-tipps-und-häufige-fragen)

---

## 1. Starten

```
python main.py
```

oder `python -m katiecad`. Optional installierst du die Zusatzpakete mit
`pip install -r requirements.txt` (nötig für DXF/DWG-Import und DXF-Export). Unter
Linux brauchst du außerdem `python3-tk`.

Die Sprache wechselst du im Menü **Einstellungen › Sprache** (Deutsch / English / Español / Français). Sie wird
gespeichert.

## 2. Das Fenster im Überblick

| Bereich | Was es tut |
|---|---|
| **Menüleiste** | Datei, Projekt, Bearbeiten, Einfügen, Ansicht, Blöcke, Elektro, Einstellungen, Hilfe |
| **Werkzeugleisten** (je eine für Werkzeug, Elektro und 3D, frei platzierbar) | Zeichenwerkzeuge (Auswahl, Linie, Polylinie, Kreis, Bogen, Rechteck, Text, Bemaßung, Stutzen, Brechen) und die Elektro-Werkzeuge (Pin, Verbindung, Querverweis, Maske, Klemme, Kabel, …). Dazu Layer, Linienart, Linienstärke, Farbe, Einheit, Maßstab und die Zoom-Symbole (Lupe +, Lupe −, Lupe „+ G“ = Zoom Grenzen, Reset). Die Zeichenwerkzeuge sind lila, die Elektro-Werkzeuge rot dargestellt. |
| **Seitenleiste** (links, F4 blendet sie aus/ein) | Rückgängig / Wiederholen und die Blattliste des Projekts |
| **Zeichenfläche** | Hier zeichnest du. Das Modell ist die Zeichnung in 1:1, das Layout das Papierblatt. |
| **Eingabezeile** | Unter der Zeichenfläche. Hier tippst du Befehle und Koordinaten. |
| **Statusleiste** | Mauskoordinaten, Zoom, Layer, Auswahl, Hinweise zum aktuellen Werkzeug und die Schalter für Objektfang, Raster und Ortho |

Der Hinweis in der Statusleiste sagt dir immer, was das aktive Werkzeug als
Nächstes erwartet. **ESC** bricht den aktuellen Vorgang ab.

## 3. Navigieren, Fangen, Befehlszeile

**Mit der Maus**

- Mausrad: zoomen (zum Mauszeiger hin).
- Rechte Maustaste gedrückt halten und ziehen: Ansicht verschieben.
- Rechter Klick ohne Ziehen (Werkzeug „Auswahl“): Kontextmenü.
- Doppelklick mit der mittleren oder rechten Taste: alles anzeigen (Zoom Grenzen).
  Mit der Taste **G** geht es auch.

**Fangen und Hilfen** (Schalter in der Statusleiste, auch per Taste)

| Taste | Funktion |
|---|---|
| F3 | Objektfang (Endpunkt, Mittelpunkt, Zentrum, Schnittpunkt – auch Linie × Kreis/Bogen und Kreis × Kreis –, Quadrant, Lot, Nächster) |
| F7 | Raster anzeigen |
| F8 | Ortho (nur waagerecht / senkrecht) |
| F9 | Rasterfang |
| F11 | Vollbild an / aus (auch Ansicht › Vollbild): ohne Titelleiste und ohne Taskleiste |

**Oberflächengröße (4K / hochauflösende Bildschirme).** Wirkt auf einem 4K-Monitor alles zu klein, stellst du unter **Einstellungen › Oberflächengröße** 100 bis 300 % ein (z. B. 150 % oder 200 %). Das vergrößert das ganze Programm – Menüs, Symbolleisten, Dialoge, Texte, Zeichenfläche – und gilt **nach einem Neustart**. Alternativ per Umgebungsvariable `KATIECAD_UI_SKALA` (z. B. `150`); sie hat Vorrang. Die Einstellung steht in der Konfigurationsdatei (`ui_skala`). Bei 100 % ändert sich nichts.

**Eingabezeile.** Du kannst Koordinaten als `x,y` eingeben und Befehle tippen,
zum Beispiel `L` (Linie), `K` (Kreis), `REC` (Rechteck), `T` (Text),
`M` (Verschieben), `KO` (Kopieren), `RO` (Drehen), `AR` (Reihe), `STR` (Strecken),
`TR` (Stutzen), `BR` (Brechen), `ZG` (Zoom Grenzen), `U` (Rückgängig),
`B` (Block erzeugen), `I` (Block/Gerät einfügen), `X` (Block auflösen; Attribute bleiben dabei Attribute, der aktuelle Wert wird zur Vorgabe). Beim Ziehen eines Linien-Endpunkts am Griff funktionieren Objektfang und Ortho.
Die Befehle gibt es auch auf Englisch.

## 4. Zeichnen und Bearbeiten

1. Wähle ein Werkzeug (Leiste oder Menü **Einfügen**), klicke Punkte in die
   Zeichnung oder tippe Koordinaten in die Eingabezeile.
2. Mit dem Werkzeug **Auswahl** markierst du Objekte: Klick auf ein Objekt, oder
   ein Rahmen aufziehen. *Von links nach rechts* markiert nur Objekte, die komplett
   im Rahmen liegen. *Von rechts nach links* markiert alles, was den Rahmen berührt.
   Weitere Objekte kommen zur Auswahl hinzu; **ESC** hebt sie auf.
3. Markierte Objekte bearbeitest du über das Menü **Bearbeiten**: Kopieren,
   Ausschneiden, Einfügen, Duplizieren, Verschieben, Kopieren mit Basispunkt,
   Drehen, Strecken, Reihe/Anordnung, Löschen (Entf).
4. Die gelben Griffe an einem markierten Objekt ziehst du, um es zu verändern.
5. Doppelklick auf ein Objekt öffnet dessen Bearbeitungsdialog (Blockattribute, Pin, Querverweis, Verbindung, Maske, Klemme, Kabel, Koordinatenfeld …). Auf einen Viewport aktiviert er ihn.
6. **Rückgängig** (Strg+Z) und **Wiederholen** (Strg+Y) stehen auch in der
   Seitenleiste.

Weitere Zeichenhilfen: **Bemaßung** (Menü Einfügen: **Radius-Bemaßung (DR)** und **Durchmesser-Bemaßung (DD)**: Kreis oder Bogen anklicken, dann die Textposition),
**Schraffur auf Auswahl** (Menü Einfügen), **Layer** (Schaltfläche „Layer…“)
und Farbe, Linienart und Linienstärke in der Werkzeugleiste.

**Suchen und Ersetzen (Strg+F, Bearbeiten › Suchen und Ersetzen, Befehl `SUCHEN`):** Gibt den Suchtext und den neuen Text ein und wähle den Bereich *Aktuelles Blatt*, *Ganzes Projekt* oder **Nur Auswahl** (sucht und ersetzt nur in den vorher markierten Objekten; ist beim Öffnen etwas markiert, steht der Bereich schon darauf). KatieCAD listet alle Treffer mit Blatt, Objektart und Feld und zeigt daneben den neuen Text. Durchsucht werden Texte, Bemaßungstexte, Querverweise, Masken (IND/TYP/PER …), Klemmen, Kabel, Pins und Block-Attribute (bei Geräten also auch deren Bezeichnung). **Doppelklick auf einen Treffer** springt zum Objekt: KatieCAD öffnet bei Bedarf das Blatt, wählt das Objekt aus und zoomt darauf; das Suchfenster bleibt offen und macht Platz. Optional: Groß-/Kleinschreibung beachten, nur ganze Wörter. *Auswahl ersetzen* ändert nur die markierten Zeilen, *Alle ersetzen* alle. Änderungen im geöffneten Blatt lassen sich mit Strg+Z zurücknehmen, Änderungen in anderen Blättern werden sofort gespeichert und lassen sich dort nicht rückgängig machen (KatieCAD fragt vorher nach).

**Eigenschaften übertragen (Bearbeiten › Eigenschaften übertragen, Befehl `EU`):** Erst das Quellobjekt anklicken, dann nacheinander die Zielobjekte. Übertragen werden Layer, Farbe, Linientyp und Linienstärke; bei Texten zusätzlich Höhe und Schriftart, bei Schraffuren Winkel und Abstand. ESC oder Rechtsklick beendet.

**Normschrift (Schriftarten „ISO“ und „ISO kursiv“):** Eine in KatieCAD eingebaute Strichschrift nach dem Vorbild von ISO 3098 / DIN 6776 (Form B): Großbuchstaben 10/10 h, Kleinbuchstaben 7/10 h mit Unterlängen 3/10 h, Strichbreite 1/10 h (fett: 1,5/10 h), Buchstabenabstand und Wortabstand wie in der Norm üblich; die kursive Variante ist 15° geneigt. Du wählst sie wie jede andere Schrift in der Schriftliste der Leiste, im Text-Dialog, in den Eigenschaften, bei Bemaßungen und Räumen, und im Dokumentations-Dialog für alle Berichtsblätter. Sie muss nirgends installiert werden und sieht auf jedem Rechner, auf dem Bildschirm und im PDF gleich aus (die Striche werden als Linien gezeichnet, also ohne Schriftdatei). Enthalten sind A–Z, a–z, 0–9, Ä Ö Ü ä ö ü ß, Ø ø Ω µ ° ± ² ³ € sowie die gängigen Satz- und Rechenzeichen; fehlende Zeichen erscheinen als Kästchen. Hinweis: Die Schrift ist eine eigene Zeichnung nach den Proportionen der Norm, keine amtliche Normvorlage. **DXF-Export (Einstellungen › DXF-Export der ISO-Schrift):** *Als Text* schreibt normale DXF-Texte mit dem Schriftstil „ISO“ (Schriftdatei `isocp.shx`, bei AutoCAD und BricsCAD vorhanden; Aussehen, Breite und Neigung können leicht abweichen) – der Text bleibt dort editierbar. *Als Linien* schreibt jeden Strich als Polylinie: sieht in jedem Programm gleich aus, ist aber kein Text mehr und die Datei wird größer. Die Wahl wird gespeichert.

**Eigene Schriften (Einstellungen › Schriften verwalten…):** Hier wählst du beliebige auf dem Rechner installierte Schriften (TrueType/OpenType) aus; sie erscheinen danach zusätzlich zu den Standardschriften in der Schriftliste der Leiste, im Text-Dialog und in den Eigenschaften. Die Auswahl wird gespeichert; zum **Entfernen** die Schrift im selben Fenster wieder abwählen („Nur gewählte“ zeigt nur die aktiven, „Alle abwählen“ leert die Liste). Die Textbreite wird mit den echten Zeichenbreiten der Schrift berechnet, im **PDF werden die Schriften eingebettet** (auch auf Rechnern ohne die Schrift lesbar). Schriften mit „(nur Bildschirm)“ (z. B. OTF mit CFF-Konturen) oder mit Einbettungsverbot erscheinen im PDF in Helvetica. Öffnest du eine Zeichnung mit einer Schrift, die hier installiert, aber nicht ausgewählt ist, wird sie für die Sitzung automatisch aktiviert; fehlt sie ganz, zeigt KatieCAD eine Ersatzschrift. Die Strichschrift der 3D-Texte ist nicht betroffen.

**Farbschema (Einstellungen › Farbschema):** Menüs, Werkzeugleisten, Seitenleisten und Dialoge gibt es in drei Farbschemata: **Violett** (Standard), **Schwarz** und **Hell**. Die Umstellung wirkt sofort und wird gespeichert, beim nächsten Start ist sie wieder da. Der Zeichnungshintergrund bleibt unberührt (er wird über *Hintergrund* eingestellt, hellen Hintergrund also dort wählen). **Der Hintergrund (Modell und Layout) ist eine reine Programmeinstellung:** Er wird auf deinem Rechner gespeichert und nicht mehr in der Zeichnungs- oder Projektdatei; eine Datei, die jemand mit weißem Hintergrund gespeichert hat, öffnet bei dir mit deinem eigenen Hintergrund (alte Dateien werden genauso gelesen, ihr gespeicherter Hintergrund wird ignoriert); Zeichnungsinhalte, Layer und gedruckte/PDF-Ausgaben ändern sich nicht. Bereits geöffnete Dialoge übernehmen das neue Schema beim nächsten Öffnen.

**Zeichenhintergrund (Einstellungen › Hintergrund Modell… / Hintergrund Layout…):** stellt die Hintergrundfarbe der Modell- bzw. der Layout-Ansicht ein – frei wählbar oder über das Feld **Vorgabe** (Standard, Weiß/Papier, Schwarz, Dunkelgrau, Hellgrau, Blau, Beige) (wird im Programm gemerkt und gilt für alle Zeichnungen).

**Rasterfarbe (Einstellungen › Rasterfarbe… / Rasterfarbe zurücksetzen; ab 1.1.6):** stellt die Farbe des Rasters im Modellbereich ein. In der Leiste unten neben *Hintergrund* gibt es dazu das Farbfeld *Raster:* und eine Auswahlliste (Standard, Violett, Grau, Blau, Grün, Rot, Orange, Weiß, Schwarz); *Standard* kehrt zur ursprünglichen Rasterfarbe zurück. Punkte sowie kleine und große Linien werden aus der gewählten Farbe und dem Hintergrund gemischt, so bleibt das Raster auf hellem und dunklem Hintergrund dezent. Die Wahl wird im Programm gemerkt und gilt für alle Zeichnungen.

**Zeichengeschwindigkeit anzeigen (Einstellungen; ab 1.1.6):** zeigt nach jedem Neuzeichnen in der Statuszeile, wie lange Modellberechnung, Elemente und Raster gebraucht haben, dazu die Zahl der Elemente und Objekte. Nützlich, um bei großen Zeichnungen Bremsen zu finden; wird nicht gespeichert.

**Versatz (Bearbeiten › Versatz, Befehle `VERSATZ` / `O`):** Abstand eingeben, Objekt anklicken, dann die Seite anklicken, auf der die Kopie entstehen soll. Funktioniert mit Linien, Kreisen, Bögen, Rechtecken und Polylinien (Ecken mit Gehrung). Ist der Abstand zu groß (nach innen), meldet KatieCAD „nicht möglich“.

**Länge ändern (Bearbeiten › Länge ändern, Werkzeugleiste, Befehl `LAENGE`):** Linie nahe an dem Ende anklicken, das sich ändern soll. Dann entweder das neue Ende anklicken (es wird auf die Linienrichtung projiziert, Objektfang darf benutzt werden) oder die Änderung in die Eingabezeile tippen: `+5` verlängert um 5, `-5` kürzt um 5, `=50` setzt die Länge auf 50 (Einheit wie im Projekt). Danach die nächste Linie anklicken oder ESC.

**Ausrichten an zwei Punkten (Bearbeiten › Ausrichten › An zwei Punkten, Befehl `AUSRICHTEN` / `ALIGN` / `AL`, wie in AutoCAD):** Objekte wählen (Enter), dann **1. Quellpunkt** (Punkt am Objekt) → **1. Zielpunkt**, **2. Quellpunkt** → **2. Zielpunkt**. Mit nur einem Punktepaar (Enter beim 2. Quellpunkt) wird das Objekt einfach verschoben; mit zwei Paaren wird es zusätzlich um den 1. Zielpunkt so gedreht, dass die Linie Quellpunkt 1–2 in Richtung Zielpunkt 1–2 zeigt. Zum Schluss fragt das Programm „Objekte anhand der Ausrichtepunkte skalieren?“ (Standard **Nein**); bei **Ja** werden sie zusätzlich so skaliert, dass beide Strecken gleich lang sind. Objektfang, Ortho und Eingabe von Koordinaten gehen wie bei Verschieben, eine Vorschau zeigt das Ergebnis; in 3D gesperrt.

**Kanten ausrichten (Bearbeiten › Ausrichten, Befehle `AUSLINKS`, `AUSRECHTS`, `AUSOBEN`, `AUSUNTEN`, `AUSMITTEH`, `AUSMITTEV`):** mindestens zwei Objekte markieren; sie werden an die linke/rechte/obere/untere Kante oder die Mitte des gesamten Auswahlrahmens verschoben.

**Manipulator (Bearbeiten › Manipulator-Untermenü, Werkzeugleiste, Befehl `MANIP`):** Schaltet ein Achsenkreuz an der Auswahl ein/aus. Auf den **roten X-Pfeil** oder den **grünen Y-Pfeil** klicken: Das Objekt bewegt sich nur auf dieser Achse. Beim Klick auf den Zielpunkt zählt nur der Anteil in Achsrichtung – auch wenn der Objektfang einen Punkt neben der Achse trifft, bleibt das Gerät auf seiner Flucht. Alternativ den Abstand tippen (`25`, `-10`). Das **gelbe Quadrat** verschiebt frei. ESC bricht ab.

**Fadenkreuz-Größe (Befehl `CURSORSIZE` oder `FADENKREUZ`):** Eine Zahl von 1 bis 100 legt die Größe des Fadenkreuzes in Prozent der Zeichenfläche fest; **100** (Standard) heißt: die Linien laufen über die ganze Fläche. Der Wert wird im Programm gemerkt. Ohne Zahl fragt das Programm danach.

**3D-Drahtmodell (Werkzeugleiste „3D:“ hinter Elektro, Menü 3D, Befehl `3D`):** Das 3D-Symbol (Würfel) schaltet die Zeichenfläche im selben Fenster auf die 3D-Ansicht um – nochmals klicken führt zurück; 2D-Werkzeuge sind in 3D gesperrt. Rückgängig/Wiederholen, Layer, Farbe, Linienstärke und alle übrigen Funktionen des Hauptfensters gelten unverändert. Die 2D-Zeichnung liegt in 3D flach auf der Grundebene (z = 0); 3D-Körper erscheinen als reines Drahtmodell (in 2D als Draufsicht).
- **Ansicht:** mittlere Maustaste = drehen, **Strg + mittlere Maustaste** (oder rechte Taste ziehen) = Ansicht verschieben, Mausrad = Zoom, Doppelklick mittlere Taste = „Alles zeigen“. Der **Ansichtswürfel** (oben rechts, ein-/ausblendbar) setzt per Klick auf eine Fläche Oben/Unten/Vorne/Hinten/Links/Rechts; mit den vier **Pfeilen** um den Würfel wechselt man weiter in die Nachbaransichten; im Würfel ziehen dreht frei. Die Symbole oben im 3D-Bereich schalten Ansichtswürfel, Perspektive und **Raster** ein/aus, setzen die isometrische Ansicht und zeigen alles.
- **Layer, Farbe, Stärke in 3D:** Die Leiste mit Layer, Farbe und Stärke gilt auch hier; **Doppelklick** auf ein Objekt öffnet die Maße (Körper/Skizzen) bzw. die Eigenschaften, **Rechtsklick** (ohne Ziehen) öffnet ein Menü: Eigenschaften, Maße ändern, **Kopieren**, **Layer dieses Objekts ausblenden**, alle Layer einblenden, Layer verwalten, Löschen. **Kopieren** (auch für Schaltschränke und alle anderen 3D-Körper): Die Kopie hängt als gelbe Vorschau an der Maus, der Objektfang rastet an Ecken anderer Objekte ein, ein Klick setzt sie ab; Rechtsklick › Kopieren erneut für weitere Kopien, Esc bricht ab, Strg+Z macht es rückgängig. **Auf ein anderes Blatt:** Objekte wählen, Strg+C (oder Strg+X), Blatt wechseln, in der 3D-Ansicht Strg+V – die Kopie hängt an der Maus, Klick setzt sie ab. So lassen sich verdeckende Objekte ausblenden, ohne in 2D zu wechseln.
- **Auf Flächen zeichnen:** Mit den **normalen Werkzeugen** Linie, Polylinie, Kreis, Bogen, Ellipse, Spline, Rechteck und Bemaßung der Werkzeugleiste (in der 3D-Ansicht wirken sie automatisch auf der Arbeitsebene bzw. als 3D-Bemaßung – es gibt keine doppelten Symbole) einfach mit der Maus über einen Körper fahren: Die **Fläche unter dem Cursor wird blau hervorgehoben**, der erste Klick zeichnet direkt auf dieser Fläche (Arbeitsebene = diese Fläche, gelb mit Raster und Achsen). Ohne Körper unter dem Cursor gilt die bisherige Arbeitsebene bzw. die Grundebene. Mit „Fläche wählen“ lässt sich eine Fläche auch vorab festlegen; „Arbeitsebene = Grundebene“ schaltet die automatische Flächenerkennung aus. Radius, Breite[xTiefe] bzw. Länge lassen sich ins Feld „Wert“ tippen (Enter; Polylinie mit Enter schließen). Die Skizze kann dann **hochgezogen** (Z-Pfeil oder „Extrudieren“, Aufsatz auf der Fläche), als **Bohrung / Tasche** in den Körper geschnitten (Symbol „Loch“, Tiefe 0 = durchgehend) oder nach unten gezogen werden (negativer Wert = Tasche in den Körper). Eine Linie ist offen und nicht extrudierbar.
- **Objektfang in 3D (OFANG):** Beim Zeichnen auf Flächen und beim Bemaßen erscheint am Fangpunkt unter dem Cursor eine **sichtbare Markierung** mit Beschriftung: Quadrat = Endpunkt (Körperecken, Linien-/Skizzenenden, Kreis-Quadrantenpunkte), Dreieck = Mitte (Kantenmitten), Kreis mit Kreuz = Zentrum (Kreise, Kappen von Zylindern/Kegeln/Kugeln), Kreuz = Rasterpunkt. Beim Bemaßen rasten alle diese Punkte im Raum ein, beim Zeichnen die Punkte, die in der Zeichenebene liegen.
- **Objektfang beim Einfügen und Verschieben (OFANG, F3):** Beim Einfügen eines Körpers/Blocks (Vorschau folgt der Maus) rasten dessen Ecken und Kantenmitten an Fangpunkten vorhandener Objekte ein (gelbes Quadrat mit Beschriftung), so lassen sich Schränke exakt aneinanderreihen oder stapeln. Beim Ziehen am Manipulator-Pfeil (X/Y/Z) rastet eine Ecke der Auswahl auf die Koordinate eines Fangpunkts anderer Objekte ein. Bei Blöcken zählen die Außenkanten (dünne Teile wie Tür, Griff und Montageplatte zählen nicht). Ohne OFANG gilt nur das Raster.
- **Farbwähler mit RAL (überall, wo man eine Farbe wählt):** Eigener Dialog im KatieCAD-Design statt des Systemfensters. Links die **RAL-Classic-Palette** (nach Gruppe 1xxx Gelb … 9xxx Weiß/Schwarz filterbar, Mausover zeigt Nummer und Name), rechts Eingabe der **RAL-Nummer** (vierstellig, z. B. `5015` Himmelblau, `3020` Verkehrsrot; mit oder ohne „RAL“; schon beim Tippen zeigt die Palette die passenden Farben, Enter übernimmt ohne den Dialog zu schließen), des **Hex-Werts** oder von **Rot/Grün/Blau**; bei freien Farben wird das ähnlichste RAL angezeigt. Dritter Reiter **„ACI (AutoCAD)“** mit dem AutoCAD Color Index 1–255 (Eingabe der **ACI-Nummer** rechts oder Klick in die Tabelle; 1 Rot, 2 Gelb, 3 Grün, 4 Cyan, 5 Blau, 6 Magenta, 7 Weiß/Schwarz, 10–249 Farbtöne, 250–255 Grau); beim DXF-Export wird die ähnlichste ACI-Farbe verwendet. Zweiter Reiter **„Farbfeld“**: Farbton-Leiste plus Feld für Sättigung/Helligkeit, dazu Zahlenfelder **Farbton 0–360** (z. B. 10 = Rot, 140 = Grün, 240 = Blau), **Sättigung** und **Helligkeit 0–100**. Die RAL-Werte sind Bildschirmnäherungen. „System-Farbwähler …“ öffnet bei Bedarf den Dialog des Betriebssystems.
- **Raster in 3D:** Es gilt derselbe Schalter wie in 2D (Statusleiste „Raster“, F7, Symbol im 3D-Bereich). Die Statusleisten-Schaltfläche „Punktiert“ stellt das Raster – auch auf der Grundebene und der Arbeitsebene – als Punkte statt Linien dar.
- **Hochziehen wie in AutoCAD:** Rechteck, Kreis oder geschlossene Polylinie in 2D zeichnen, in 3D auswählen und den **blauen Z-Pfeil** nach oben oder unten ziehen (oder Pfeil anklicken, Höhe in das Feld „Wert“ tippen, Enter).
- **Markieren mit Rahmen (wie in 2D):** Auf leere Fläche klicken und ziehen. Von **links nach rechts** (cyan) werden nur komplett eingeschlossene Objekte gewählt, von **rechts nach links** (grün) alle, die der Rahmen berührt; die Treffer leuchten vorab magenta. Umschalt/Strg + Rahmen fügt zur Auswahl hinzu, ein einfacher Klick ins Leere hebt die Auswahl auf. Ansicht drehen/verschieben bleibt auf Mittel- bzw. Strg+Mitteltaste und rechter Taste.
- **Strecken in 3D (Bearbeiten › Strecken, Befehl `STRECKEN` / `ST`, wie in 2D):** 3D-Objekte wählen (auch Schaltschränke), Befehl starten, **Basispunkt an der Seite klicken, die verschoben werden soll** (z. B. auf die Oberkante; Ecken, Mitten, Zentren rasten ein), dann **Zielpunkt klicken oder den Abstand tippen** (z. B. `200`, Enter – es wird in die Richtung gestreckt, in der die Maus vom Basispunkt aus steht; mit `-200` umgekehrt). Die Achse ist die Hauptrichtung der Mausbewegung, die Vorschau zeigt das Ergebnis gelb. Die Seite des Basispunkts wandert um den Abstand: große Teile (Korpus, Tür, Seitenwände) werden dabei länger oder kürzer, kleine Teile an dieser Seite (Leisten, Beschläge) wandern mit, alles andere bleibt. Nicht streckbar sind Körper auf Arbeitsebenen, Kugeln, vereinigte Körper und Körper mit Ausschnitten – sie bleiben unverändert (die Meldung zählt sie). Strg+Z macht es rückgängig.
- **Drehen (Symbol „Drehen“, Menü 3D › Drehen um Achse…, `3DDREHEN`):** Auswahl um die X-, Y- oder Z-Achse durch den Manipulator-Ursprung drehen (Winkel in Grad, positiv gegen den Uhrzeigersinn). 3D-Körper, Blöcke, Skizzen und 3D-Bemaßungen drehen um jede Achse, 2D-Formen nur um Z. Senkrechte Bohrungen wandern mit dem Körper. Im Rechtsklickmenü einer Auswahl stehen **Drehen** (Basispunkt klicken, dann Winkel mit der Maus oder als Gradzahl in der Eingabezeile; um die senkrechte Achse) und **3D drehen** (Dialog, Achse wählbar, wie hier).
- **Kanten abrunden (Symbol „Kanten abrunden“, `3DABRUNDEN`):** Dialog mit Radius und Auswahl: **obere Kanten** (Rand der Oberseite, „von oben abgeschliffen“), **untere Kanten** und/oder **senkrechte Kanten** (Ecken von oben gesehen). Gilt für Quader, Prismen und Zylinder (senkrechte Kanten nur bei Körpern mit Ecken); zu große Radien werden begrenzt. Das Abrunden erscheint im Drahtmodell als Schichtlinien.
- **Manipulator versetzen:** Den kleinen **orangen Kreis** schräg unterhalb des gelben Quadrats anklicken (oder Symbol „Manipulator versetzen“, `3DPIVOT`), dann Punkt anklicken (Ecken, Mitten, Zentren rasten ein) – der Manipulator sitzt dann dort und dient als Drehpunkt. Er wandert mit dem Objekt mit und springt bei neuer Auswahl in die Mitte zurück (oder Menü 3D › Manipulator zentrieren). **In 2D:** ebenfalls den orangen Kreis anklicken (oder Bearbeiten › Manipulator versetzen), dann den neuen Ursprung klicken (Objektfang möglich); „Manipulator zentrieren“ stellt die Mitte wieder her.
- **Durchbrüche in der 2D-Ansicht:** Aussparungen, die nicht von oben offen sind (Seitenflächen, Unterseite), erscheinen in der Draufsicht **gestrichelt** (verdeckt); von oben offene Löcher bleiben durchgezogen. Liegen mehrere Körper mit Flächen in derselben Ebene, wird die Bohrung in den Körper geschnitten, in dessen Fläche die Skizze liegt.
- **3D-Manipulator:** Die Pfeile X (rot), Y (grün), Z (blau) verschieben die Auswahl nur auf dieser Achse; bei eingeschaltetem Fang rastet der Abstand ein. Mit dem Symbol „Z-Pfeil ändert Höhe“ ändert der Z-Pfeil bei Prisma/Pyramide die Höhe, statt zu verschieben. **Exakter Abstand:** Während du am Pfeil ziehst (Maus gedrückt), einfach die Zahl tippen, z. B. `300` (Rücktaste löscht, `-` für die Gegenrichtung) und mit **Enter** übernehmen: Der Körper wandert genau um diesen Betrag (in der gewählten Einheit) auf der Achse, die Maus wird währenddessen ignoriert. Ebenso geht es nach einem Klick auf den Pfeil (ohne Ziehen): Zahl tippen, Enter – oder die Zahl in die Eingabezeile unten schreiben bzw. in das Feld „Wert“.
- **Direkte Körper:** Quader, Zylinder, Kegel, Pyramide, Kugel (Symbole, Menü 3D oder Befehle `QUADER`, `ZYLINDER`, `KEGEL`, `PYRAMIDE`, `KUGEL`). Maße und Position im Dialog eingeben oder die Position per Klick auf die Grundebene wählen (dazu die Ansicht schräg oder von oben wählen).
- **Schaltschrank (Symbol „Schaltschrank“, Menü 3D, Befehl `SCHRANK`):** Fertiger Block aus einfachen Körpern. Im Dialog wählt man eine gängige Größe aus der Liste (11 Standardgrößen von Kompakt- bis Reihenschrank, Angabe Breite x Höhe x Tiefe) oder „Freie Maße“; Maße bleiben änderbar. Optional **mit/ohne Montageplatte** (Maße passend zur Größe, bei freien Maßen frei einstellbar) optional eine **Tür** (mit eckigem Türgriff und Schloss, Griff wahlweise rechts oder links) und **Seitenwand links/rechts** (dünne Bleche, leicht eingerückt, damit sie im Drahtmodell sichtbar sind) sowie ein **Sockel** (ohne, 100, 150 oder 200 mm) als Kasten unter dem Schrank. Die Vorderseite zeigt nach vorn (−Y), die Montageplatte sitzt hinten. Der Block lässt sich wie jeder 3D-Block verschieben, drehen und auflösen (Teile: Sockel, Schaltschrank, Montageplatte).
- **Maße nachträglich ändern (`3DMASS`, Doppelklick):** Körper oder Skizze wählen – Breite, Tiefe, Höhe, Radius (bei freien Formen Skalierung in %) ändern.
- **3D-Bemaßung:** Symbol „3D-Bemaßung“, zwei Punkte klicken (Körperecken rasten ein), dann die Lage der Maßlinie. Die Bemaßung funktioniert aus jeder Ansichtsrichtung, ohne in 2D zu wechseln; in 2D erscheint sie projiziert.
- **Text in 3D:** Werkzeug „Text“ der Werkzeugleiste (in 3D automatisch 3D-Text): Mit der Maus über eine Körperfläche fahren (Fläche wird hervorgehoben, Fang rastet ein), Punkt klicken, im Dialog Text, Texthöhe und Winkel in der Fläche eingeben (Zeilenumbruch mit ` | `). Der Text **liegt auf der gewählten Fläche bzw. Arbeitsebene** (wie die 3D-Linien), als einfache Strichschrift; die linke untere Ecke sitzt am geklickten Punkt. **Doppelklick** bearbeitet ihn, Verschieben/Drehen/Löschen wie bei anderen Objekten. In 2D erscheint er auf Flächen von oben als normaler Text, auf senkrechten Flächen als Linien.
- **Abstand in 3D (`MESS`, `DI`):** In der 3D-Ansicht misst MESS den Abstand zweier Raumpunkte (Fang auf Ecken/Mitten/Zentren) und zeigt Abstand sowie dX, dY, dZ in der Statuszeile – ohne dass eine Bemaßung angelegt wird. Weitere Punktpaare messen, ESC beendet (die Messlinien verschwinden dann).
- **Eigenschaften (Doppelklick):** Linie mit Feld **Länge** (Änderung verschiebt den Endpunkt, Punkt 1 bleibt); Rechteck mit **Breite/Höhe** und Größenänderung ab Ecke 1 oder beidseitig um die Mitte.
- **Eingabe beim Zeichnen in 3D:** Die **Eingabezeile** unten funktioniert wie in 2D: erster Punkt als `x,y` auf der Arbeitsebene, dann Kreis = Radius, Rechteck = `Breite,Höhe` (oder `Breite x Höhe`), Linie = Länge oder `Länge<Winkel`, Polylinie = `x,y` oder `@dx,dy` (Enter ohne Text schließt). Alternativ das Feld „Wert“ im 3D-Bereich. **OFANG (F3)** und **ORTHO (F8)** gelten auch in 3D: ohne OFANG rastet nur das Raster ein; ORTHO beschränkt Linien/Polylinien auf die X- oder Y-Richtung der Fläche und Maße/Abstände auf eine Raumachse.
- **2D-Funktionen in 3D:** Bogen, Ellipse, Spline, Stutzen, Brechen, die Elektro-Werkzeuge sowie Länge, Abrunden/Fase, Versatz und Ausrichten sind in der 3D-Ansicht **ausgegraut und gesperrt** (Meldung „nur in 2D“) – man bleibt in 3D und kann sie erst nach dem Zurückschalten nutzen.
- **3D im Viewport (Layout):** Viewport anklicken und im Layout das 3D-Symbol drücken – der Viewport zeigt das Modell isometrisch als Drahtmodell (das Layout bleibt stehen, das 3D-Fenster ersetzt es nicht mehr). Viewport per Doppelklick aktivieren (ein Doppelklick in einen anderen Viewport wechselt direkt dorthin, ein Doppelklick außerhalb verlässt die Viewport-Ansicht – so zeigt jeder Viewport eine eigene Ansicht), dann **mittlere Maustaste ziehen = drehen**, rechte Taste = verschieben, Mausrad = Zoom. Rechtsklick › „3D-Ansicht in diesem Viewport“ bietet Standardansichten (Isometrisch, Oben, Vorne …) oder übernimmt die Kamera der 3D-Ansicht. Der Viewport wird mit Maßstab gedruckt und als PDF ausgegeben. 3D-Symbol erneut oder „Zurück zur 2D-Ansicht“ stellt den Normalzustand wieder her.
- **Etage je Viewport (Layout):** Im Layout hat jeder Viewport sein eigenes Feld **Etage** (Viewport-Leiste, Viewport-Eigenschaften per Doppelklick oder Ansicht › Etage bei aktivem/ausgewähltem Viewport). „Gesamt“ zeigt alle Etagen, eine Zahl zeigt nur diese Etage (wie Ansicht › Etage im Modell: ohne Dach, Decke über der Etage ausgeblendet, Treppe von unten gestrichelt). Das gilt für 2D- und 3D-Viewports, für die Bildschirmanzeige, den Druck, PDF, DXF und DWG und unabhängig von der Etagenansicht des Modells. So lassen sich mit einer Zeichnung mehrere Layouts (oder Viewports) mit je einer anderen Etage anlegen.
- **3D-Block:** Mehrere 3D-Körper auswählen › Symbol „3D-Block bilden“ (`3DBLOCK`); der Block wird als Einheit gewählt und verschoben. Er dient nur der Übersicht und hat keine elektrische Funktion. „3D-Block auflösen“ trennt ihn wieder.
- **3D-Körper verschmelzen (Menü 3D, Befehl `3DVERSCHMELZEN`, Rechtsklick › „Körper verschmelzen“):** Mindestens zwei 3D-Körper (auch ganze 3D-Blöcke wie Schränke) auswählen. Sie werden zu **einem** Körper vereinigt (Boolesche Vereinigung): Überlappungen und Kanten im Inneren verschwinden, es bleibt nur die gemeinsame Außenhaut; Bohrungen und Ausschnitte der Teile bleiben erhalten. Der neue Körper lässt sich wie jeder andere verschieben, drehen, skalieren, kopieren und löschen, wird mit dem Projekt gespeichert und funktioniert mit „Verdeckte Kanten ausblenden“ und im PDF. **Grenzen:** Die Teile können danach nicht mehr einzeln bearbeitet werden (Höhe ziehen, Löcher und Abrunden sind für den verschmolzenen Körper nicht möglich, Größe nur per Faktor; Strg+Z stellt die Einzelkörper wieder her). Runde Körper werden als Vieleck verschmolzen (glatte Übergänge zeichnet KatieCAD nicht als Kante, die Linien der Ausgangskörper bleiben erhalten). Körper, die sich nicht berühren, werden trotzdem zu einem Objekt (mit getrennten Teilen) zusammengefasst. Ein Schrank wird dabei zur reinen Außenhülle – die Montageplatte im Inneren verschwindet.
- **Verdeckte Kanten ausblenden:** Der Knopf *Verdeckte Kanten ausblenden* in der 3D-Leiste (Würfel mit gestrichelten Rückkanten) zeigt die Körper wie ein massives Modell: Kanten, die von einem Körper davor verdeckt werden, verschwinden (gestrichelte Rückkanten gibt es bewusst nicht), und ein Schrank hat nur noch eine mögliche Ansicht. Ein **Schrank ohne Tür ist vorne offen**, auch ohne Montageplatte: Innenraum (und ggf. Montageplatte) bleiben sichtbar, auch wenn der Schrank gedreht wurde. Beim Drehen, Verschieben und Zoomen zeigt KatieCAD zur Geschwindigkeit das volle Drahtmodell und rechnet danach neu. Ausgewählte Körper sind nur an den sichtbaren Kanten hervorgehoben.
- **Verdeckte Kanten im Layout und im PDF:** Im Layout steht dieselbe Einstellung pro Viewport zur Verfügung: Rechtsklick auf den Viewport › *3D-Ansicht in diesem Viewport* › *Verdeckte Kanten ausblenden* (Haken = an). Sie wird mit dem Projekt gespeichert, bleibt beim Wechsel der Standardansicht erhalten und gilt auch für die PDF-Ausgabe. „Kamera aus 3D-Ansicht übernehmen“ übernimmt den Zustand des 3D-Knopfs mit. So lässt sich z. B. ein Schrank einmal im 3D darstellen, verdeckt und sauber gedruckt.
- **Schranktüren pro Viewport ausblenden (ab 1.1.3):** Rechtsklick auf den Viewport › *3D-Ansicht in diesem Viewport* › *Schranktüren ausblenden* (Haken = an). Tür, Türgriff und Schloss aller Schränke verschwinden nur in diesem Viewport; das Modell bleibt unverändert. Ein Schrank mit Montageplatte kann so im selben Layout einmal mit und einmal ohne Tür erscheinen, ohne ihn doppelt zu zeichnen (Viewport 1: Front mit Tür, Viewport 2: offen mit Montageplatte, Viewport 3: Seite). Der Schrank ohne Tür ist vorne offen (siehe verdeckte Kanten). Die Einstellung wird gespeichert, wirkt auf Objektfang, Bemaßung und PDF-Ausgabe und bleibt beim Wechsel der Standardansicht erhalten.
- **Viewcube und „Verdeckt“-Knopf im Layout:** Ein 3D-Viewport zeigt, sobald er **ausgewählt oder aktiv** ist (beim Einschalten von „3D-Ansicht“ wird er automatisch ausgewählt), oben rechts den Viewcube mit Drehpfeilen: Klick auf eine Würfelfläche setzt die Standardansicht (Oben, Vorne, Links …), die Pfeile drehen in 90°-/45°-Schritten, Ziehen am Würfel dreht frei. Darunter schaltet der Knopf **Verdeckt** (Haken = an) die verdeckten Kanten dieses Viewports um – dieselbe Einstellung wie im Rechtsklick-Menü. Der Würfel erscheint nur am Bildschirm, nie im Druck oder PDF, und nur bei ausreichend großen Viewports. Jede Änderung ist mit Strg+Z rückgängig zu machen.
- **Verschieben und Kopieren von Punkt zu Punkt in 3D:** Objekt(e) auswählen, dann in der 3D-Leiste auf *Verschieben von Punkt zu Punkt* klicken (oder Bearbeiten › Verschieben (Basispunkt) bzw. Befehl `V`/`M`, Kopieren mit `CO` – im 3D-Fenster gelten sie jetzt räumlich). Zuerst den **Basispunkt** klicken, z. B. eine Ecke des Schranks, dann den **Zielpunkt**, z. B. die Ecke eines anderen Objekts. Beide Punkte rasten bei eingeschaltetem Objektfang (F3) auf **Ecken, Kantenmitten und Zentren** ein (gelber Marker mit Bezeichnung); ORTHO (F8) beschränkt die Bewegung auf eine Achse. Während des Zeigens zeigt eine gestrichelte Vorschau die verschobene Auswahl samt Abstand. ESC bricht ab, Strg+Z macht es rückgängig. Beides steht auch im **Rechtsklick-Menü** (*Verschieben mit Basispunkt*, *Kopieren mit Basispunkt*). Das Ziehen an den Achsen des Manipulators rastet weiterhin achsweise ein. **Grenzen:** Fangpunkte sind Ecken, Mitten und Zentren; Schnittpunkte von Kanten gibt es im Raum nur selten (zwei Linien treffen sich dort fast nie exakt) und werden nicht gefangen.
- **Objektfang im Layout auf Viewport-Inhalt:** Im Layout rasten Linie, Bemaßung, Text und alle anderen Werkzeuge jetzt auch auf Punkte **im Viewport** ein, ohne dass der Viewport aktiviert sein muss. Bei **2D-Viewports** gelten alle Fangarten des Modells (Endpunkt, Mitte, Zentrum, Quadrant, Schnittpunkt …), bei **3D-Viewports** die **Ecken, Kantenmitten und Zentren** der Körper in der gezeigten Ansicht (bei eingeschalteten verdeckten Kanten nur Punkte auf sichtbaren Kanten). Objekte im Layout selbst haben Vorrang. Die Fangarten lassen sich wie gewohnt einzeln abschalten (F3 schaltet alles aus). Dazu zeigt eine **Bemaßung im Layout**, deren Punkte in einem Viewport liegen, jetzt den **Modellwert** (Papierabstand geteilt durch den Maßstab des Viewports) statt der Millimeter auf dem Papier; so lässt sich ein in 3D konstruierter Schrank im Layout maßstabsgerecht bemaßen. Liegen die Punkte außerhalb eines Viewports, bleibt es beim Papiermaß; mit „Text überschreiben“ lässt sich der Wert jederzeit ändern. Winkelmaße sind nicht betroffen.
- **Klemme als Rechteck:** Im Dialog der Klemme (Setzen und Doppelklick) wählst du unter *Darstellung* zwischen **Kreis** (wie bisher) und **Rechteck mit Nummer**. Das Rechteck ist 5 × 8 mm groß, NUM steht in der Mitte, IND links daneben, die Anschlüsse liegen oben und unten in der Mitte. Setzt du Klemmen im Abstand von 5 mm nebeneinander (Eingabe oder Raster 5), liegen die Rechtecke bündig und bilden eine Klemmleiste; die Ecken und Seitenmitten rasten beim Objektfang. Für die Klemmen 2, 3 … kannst du *anzeigen* bei IND abwählen, dann steht die Bezeichnung (z. B. -X1) nur einmal vor der Reihe. Beide Darstellungen lassen sich mischen; Klemmenplan, Netz und Prüfungen verhalten sich gleich. Alte Zeichnungen bleiben unverändert (Kreis).
- **Felder der Klemme ausblenden:** Im Dialog der Klemme (Setzen und Doppelklick) hat jedes Feld (IND, MAN, TYP, PER, NUM) den Haken *anzeigen*, wie bei den Geräten. Ausgeblendete Felder erscheinen nicht in der Zeichnung, bleiben aber für Klemmenplan, Geräte- und Stückliste erhalten; die sichtbaren Zeilen rücken nach oben. Dasselbe gilt für die Geräte-Maske. Die Auswahl der nächsten Klemme wird beim Setzen mehrerer Klemmen beibehalten.
- **Fenstergröße:** Das Hauptfenster hat eine Mindestgröße (1010 × 600 Pixel, auf kleineren Bildschirmen die Bildschirmgröße), damit Werkzeugleisten, Statusleiste und Eingabezeile immer benutzbar bleiben.
- **Echte Maße im Viewport:** Eine Bemaßung im Layout misst die **Projektion** der Punkte auf dem Papier. Sie zeigt nur dann die echte Länge, wenn die Ansicht genau auf eine Achse ausgerichtet ist (Vorne, Hinten, Links, Rechts, Oben, Unten) und nicht perspektivisch ist. Schon wenige Grad Schräglage verfälschen das Maß (z. B. 150 mm Sockel → 149,70 mm, und Punkte in unterschiedlicher Tiefe, etwa Vorder- und Hinterkante, verschieben sich gegeneinander). Beim Drehen eines Viewports (mittlere Maustaste oder Viewcube) rastet die Ansicht deshalb **bis 4° neben einer Standardrichtung exakt ein**. Für eine bereits schräg stehende Ansicht: Rechtsklick › *3D-Ansicht in diesem Viewport* › *Vorne* (usw.).
- **Rechtsklick im Layout über einem Viewport:** Liegt unter dem Mauszeiger ein Objekt (Bemaßung, Text, Linie …), öffnet sich dessen Menü mit *Verschieben (Basispunkt)*, *Kopieren (Basispunkt, mehrfach)* und *Kopieren mit Basispunkt*; nur auf dem freien Viewport erscheint das Viewport-Menü. Das Viewport-Menü selbst hat jetzt dieselben drei Einträge für den Viewport-Rahmen.
- **Maßtext und weitere Eigenschaften der Bemaßung:** Doppelklick auf eine Bemaßung (oder Rechtsklick › Eigenschaften, Strg+1) öffnet die Eigenschaften der Bemaßung – dort steht auch das Feld *Angezeigter Text* mit dem gemessenen Wert daneben. Dort kann ein beliebiger Text stehen, z. B. **150**, auch wenn das Maß etwas anderes misst; `<>` steht für den gemessenen Wert („<> mm“, „ca. <>“); *Messwert wiederherstellen* (oder leeres Feld) zeigt wieder den gemessenen Wert. Der Befehl `MASSTEXT` öffnet dieselben Eigenschaften. Der Text wird mit der Zeichnung gespeichert und erscheint auch im PDF. Strg+Z macht es rückgängig. **Texthöhe, Schriftart, Pfeilgröße und Endstück** (*Pfeil* oder *Schrägstrich* – der diagonale Strich der Architekturbemaßung; für neue Bemaßungen auch in der Werkzeugleiste) stellen Sie ebenfalls dort ein; im Eigenschaftenfenster (Strg+1) gilt das auch für mehrere Bemaßungen auf einmal (der Textwinkel bleibt bei Bemaßungen gesperrt, er ergibt sich aus der Maßrichtung). **Nachkommastellen** (0 bis 6, z. B. 800 oder 800,0000) stellen Sie ebenfalls dort oder per Rechtsklick › *Nachkommastellen* ein; für neue Bemaßungen gilt der Wert in der Werkzeugleiste.
- Alles andere bleibt ein einfaches Drahtmodell (keine Flächen, kein Rendering).

**Werkzeugleisten platzieren (Ansicht › Werkzeugleisten, oder am Griff ⋮⋮ ziehen):** Es gibt je eine Leiste für **Werkzeug**, **Elektro** und **3D**. Der ☰-Knopf zum Ein-/Ausblenden der Seitenleiste hat einen festen Platz **unten links** in der Statusleiste (auch mit F4) und bleibt sichtbar, wenn die Seitenleiste ausgeblendet ist. Jede lässt sich getrennt oben, unten oder rechts andocken – den Griff am Anfang der Leiste zum gewünschten Fensterrand ziehen und loslassen, sie rastet dort ein. Oben/unten liegen die Leisten nebeneinander und brechen bei schmalem Fenster in eine neue Zeile um; rechts umbrechen die Symbole in mehrere Spalten. Die **Reihenfolge** ändert man über Ansicht › Werkzeugleisten › „Weiter nach vorn / hinten“ oder indem man den Griff auf eine andere Leiste zieht (z. B. Elektro vor Werkzeug). Die Wahl wird für jede Leiste gespeichert. **Links:** Eine Leiste lässt sich auch **links neben der Projekt-Seitenleiste** andocken (Griff auf die Seitenleiste bzw. an den linken Rand ziehen und loslassen oder Ansicht › Werkzeugleisten › Leiste › Links). **Aus- und einblenden:** Rechtsklick auf eine Leiste (auch auf ihre Symbole) › „Werkzeugleiste … ausblenden“ – dasselbe Menü bietet jede ausgeblendete Leiste zum Einblenden an, dazu „Alle Werkzeugleisten einblenden“ und „Standardanordnung wiederherstellen“; ebenso unter Ansicht › Werkzeugleisten (Haken „Anzeigen“ je Leiste). Sind alle Leisten ausgeblendet, bleibt oben ein kleiner Knopf „Werkzeugleisten einblenden…“ stehen – die ursprüngliche Ansicht lässt sich also immer wiederherstellen. Die Wahl wird gespeichert.

**Schnellauswahl (Bearbeiten › Schnellauswahl, Befehl `QS`):** wählt alle Objekte mit einer Objektart, einem Layer, einer Farbe oder einem Linientyp. Mehrere Kriterien gelten gemeinsam (UND). Optional: alles außer den Treffern auswählen oder zur bestehenden Auswahl hinzufügen.

**Kettenbemaßung (Einfügen › Bemaßung › Kettenbemaßung, Befehl `KETTE`):** zwei Messpunkte und die Lage der Maßlinie wie bei der normalen Bemaßung; danach reicht je ein Klick pro weiterem Punkt, und jede neue Maßzahl setzt am letzten Punkt auf derselben Maßlinie an. ESC oder Rechtsklick beendet.

**Messen (Bearbeiten › Messen, Befehle `MESS` / `DI`):** Zwei Punkte anklicken (mit Objektfang). KatieCAD zeigt Abstand, dX, dY und Winkel in der Statuszeile und zeichnet die Messstrecke ein. Mit weiteren Klicks messen Sie weiter, ESC oder Rechtsklick beendet. Die Werte erscheinen in der aktuellen Einheit.

**Abrunden und Fase (Bearbeiten › Abrunden / Fase, Befehle `ABRUNDEN` oder `F`, `FASE`):** Radius bzw. Fasenabstände eingeben, dann nacheinander zwei Linien anklicken. Die Linien werden an der Ecke gekürzt (oder verlängert) und mit einem Bogen bzw. einer Fasenlinie verbunden; behalten wird jeweils die längere Seite. Radius 0 bzw. Abstand 0 schließt nur die Ecke. Du kannst auch ein **Rechteck oder eine Polylinie** anklicken: Klick auf eine Ecke rundet nur diese Ecke, Klick auf eine Kante alle Ecken; das Objekt wird dabei in Linien und echte Bögen aufgelöst. Bei parallelen Linien oder zu großem Radius meldet KatieCAD „nicht möglich“. Der Dialog merkt sich die letzten Werte; ESC beendet.

**Ellipse und Spline (Einfügen › Ellipse / Spline, Befehle `ELLIPSE`, `SPLINE`):** *Ellipse:* Mittelpunkt, Ende der ersten Achse, dann die Länge der zweiten Halbachse (Klick oder Koordinaten in der Eingabezeile). Mit den Griffen verändern Sie Mitte und beide Halbachsen, auch Drehen, Skalieren und Spiegeln funktionieren. *Spline:* Stützpunkte nacheinander setzen, die Kurve läuft glatt durch alle Punkte; Enter oder Rechtsklick beendet, ein Klick auf den Startpunkt schließt die Kurve. Jeder Stützpunkt hat einen Griff. Beim DXF-Export werden beide als Polylinie ausgegeben (DXF-Import von Ellipsen/Splines bleibt als Polylinie). Beim Einfügen in Blöcke/Auflösen werden sie zu einfachen Polylinien.

**Räume (Einfügen › Raum, Knopf „Raum“, Befehl `RAUM`; ab 1.1.3):** Die **Ecken des Raums** (beliebig viele, auch L- oder U-förmig) nacheinander anklicken, mit Objektfang gern an den Wandinnenecken; ein Klick auf den ersten Punkt (oder Enter / Rechtsklick) schließt den Raum. Dann Raumnummer und Raumbezeichnung eintragen. Darunter erscheint die **Fläche in m²**, automatisch berechnet (Zeichnungseinheit mm). Der Kasten ist **unsichtbar** – nur die Schrift ist zu sehen. Ein Klick auf die Schrift wählt den Raum und zeigt den Kasten mit **Eckgriffen**: damit ändern Sie die Raumgröße (die Fläche rechnet sich neu); der Griff in der Mitte verschiebt nur die Schrift. Doppelklick auf die Schrift (oder Rechtsklick › *Raum bearbeiten*) ändert Nummer, Bezeichnung, **Schriftart** (auch fett) und Schrifthöhe. Die Räume liegen auf der Ebene „Räume“ (ausblendbar); PDF und DXF enthalten nur die Schrift.

**Wände, Türen und Fenster (Einfügen › Wand / Tür in Wand / Fenster in Wand, Befehle `WAND`, `TUER`, `FENSTER`; ab 1.1.3):** Für Gebäudegrundrisse, nur in 2D. *Wand:* Das Werkzeug fragt zuerst die **Wandstärke** (mm) und die **Lage der gezeichneten Linie** (Wandmitte, linke oder rechte Wandkante) ab. Dann die Eckpunkte nacheinander anklicken (oder Koordinaten bzw. Länge und Winkel in der Eingabezeile); Enter oder Rechtsklick beendet, ein Klick auf den Startpunkt (oder `S`) schließt einen Raum. Die Wand erscheint mit beiden Wandflächen und Gehrungsecken auf einer **eigenen Ebene „Wände“**, die automatisch angelegt wird. Sie lässt sich wie jedes Objekt verschieben, drehen, skalieren, spiegeln und kopieren, hat Objektfang auf allen Kanten und Ecken (zum Bemaßen) und wird durch Klick auf den Wandkörper ausgewählt; **Doppelklick** ändert Wandstärke, Lage der Linie und die **Schraffur** (keine, schräg 45°, Kreuz oder **Vollfläche**; Linienabstand einstellbar, Standard 180 mm) – die Schraffur füllt nur den Wandkörper, lässt Tür- und Fensteröffnungen frei und braucht keinen Schraffurbefehl; per Rechtsklick › *Wand schraffieren (an/aus)* oder Befehl `WANDSCHRAFFUR` geht es mit einem Klick. **Wände verbinden:** Knopf *Wände verbinden* in der Werkzeugleiste (oder *Einfügen › Wände verbinden*), dann die beiden Wände nacheinander anklicken – sie werden sofort verschmolzen. Alternativ zwei Wände markieren und Rechtsklick › *Wände verbinden* oder Befehl `WANDVERBINDEN`. Beide Wände werden an ihren nächstgelegenen Enden zu **einer** Wand mit sauberer Gehrungsecke: die Mittellinien werden bis zum gemeinsamen Schnittpunkt verlängert oder gekürzt, auch bei zwei gegenüberliegenden Enden in einer Flucht (kleine Lücke wird überbrückt). Türen und Fenster bleiben dabei, wie sie aussehen. Nicht möglich sind geschlossene Wände (Räume), parallele Wände weit auseinander und Enden, die zu weit vom Eckpunkt entfernt sind (dann erscheint eine Meldung); **Wand schließen:** Dieselbe Wand ein zweites Mal anklicken (oder eine Wand wählen › Rechtsklick › *Wand schließen*): Anfang und Ende werden zu einer sauberen Gehrungsecke verbunden und die Wand ist geschlossen. **T-Anschluss:** Liegt das Ende der einen Wand vor oder in der Mitte der anderen, wird es auf deren Mittellinie verlängert bzw. gekürzt (zwei Wände bleiben bestehen). **Berühren oder überlappen sich Wände, bilden sie automatisch eine gemeinsame Kontur:** Wandflächen und Schraffur innerhalb einer anderen Wand werden nicht gezeichnet. Mit **Ortho (F8)** lassen sich auch Wandpunkte beim Ziehen an den Griffen waagerecht/senkrecht zum Nachbarpunkt führen. (Der Knopf „Länge ändern“ daneben ist ein eigenes, älteres Werkzeug und hat mit Wänden nichts zu tun.) *Türmodelle:* Beim Wählen von „Tür“ oder „Fenster“ erscheint **zuerst das Eigenschaftsfenster** (die Werte gelten für alle folgenden Klicks); bei Türen wählen Sie das **Modell**: *Einflügelig*, *Doppeltür* (zwei gleiche Flügel), *Doppeltür mit größerem Flügel* (Anteil in % einstellbar; der Haken „Großen Flügel auf die andere Seite“ tauscht die Seite) *Rolltor* (gestrichelte Linie in der Wandöffnung, ohne Türblatt) oder *Schiebetür* (Pfeil in Schieberichtung, ohne Bogen; der Haken schiebt sie zur anderen Seite). **Jede Tür** zeigt im Grundriss gestrichelte Linien über die Öffnung an beiden Wandseiten (Türrahmen); in der 3D-Ansicht stehen Türflügel **geöffnet** (90°, zur Aufschlagseite), die Schiebetür liegt neben der Öffnung vor der Wand. Beim Modellwechsel werden übliche Maße vorgeschlagen. *Tür und Fenster* sind **eigene, ganz normale Objekte:** Werkzeug wählen und auf die Wand klicken – das Objekt sitzt dort und richtet sich nach Richtung und Stärke der Wand; eine Tür schneidet automatisch die Lücke in die Wand. Sie lassen sich danach **wie jedes Objekt auswählen, verschieben (Mittelgriff oder Verschieben mit Basispunkt), kopieren, spiegeln, drehen und löschen**; mit den beiden Endgriffen ändern Sie die Breite. **Doppelklick auf eine Tür/ein Fenster** öffnet nur deren Eigenschaften: Breite, Höhe (bei Fenstern auch Brüstung) und bei Türen die Haken *Scharnier auf der anderen Seite* und *Tür öffnet zur anderen Wandseite*. Dieselben beiden Umschalter stehen im Rechtsklick-Menü. Eine Wand kann beliebig viele Türen und Fenster haben. DXF und PDF geben alles als Linien aus; als Block gespeichert werden Wand, Türen und Fenster zu einfachen Linien. **Wandhöhe und 3D (ab 1.2.1):** Jede Wand hat eine **Wandhöhe** (Standard 2500 mm; im Dialog vor dem Zeichnen und per Doppelklick). In der 3D-Ansicht erscheinen Wände als Körper mit dieser Höhe; Türen schneiden eine Öffnung bis zur Türhöhe, Fenster eine Öffnung zwischen **Höhe vom Boden** (das frühere „Brüstung“) und Brüstung + Fensterhöhe; darüber und darunter bleibt die Wand stehen. Türblatt und Fensterscheibe werden als dünne Platten angezeigt. Alte Dateien bekommen 2500 mm. Die Wand ist ein Körper aus einem Stück (keine Trennlinien an Türen/Fenstern). **Bauen direkt in 3D:** Die Knöpfe der Leiste „Bau“ (Wand, Tür, Fenster, Durchbruch, Wände verbinden, Raum) funktionieren auch in der 3D-Ansicht: *Wand* und *Raum* – Eckpunkte auf dem Boden anklicken (Objektfang, ORTHO, Koordinaten/Länge/`Länge<Winkel` tippen; Enter beendet, Esc bricht ab; der Raum bleibt eine flache 2D-Fläche); *Tür/Fenster/Durchbruch* – auf die Wand klicken. Doppelklick auf Wand, Tür oder Fenster öffnet dieselben Eigenschaften wie in 2D (inkl. Höhe vom Boden); im Rechtsklickmenü stehen die Umschalter für Scharnier/Öffnungsrichtung. Mit dem blauen **Z-Pfeil** des Manipulators verschieben Sie ein Fenster/eine Tür in der Höhe (Höhe vom Boden), X/Y entlang der Wand. **Boden / Decke** (Einfügen › Boden / Decke, Befehl `DECKE`/`BODEN`, Leiste „Bau“; auch in 3D): Das Werkzeug fragt **Art**, **Dicke** und **Höhe** (Boden: Höhe = Oberkante, die Platte liegt darunter; Decke: Höhe = Unterkante, die Platte liegt darüber, z. B. Wandhöhe); danach die Eckpunkte wie beim Raum anklicken, ein Klick auf den ersten Punkt (oder Enter) erzeugt die Platte (Ebene „Decken“, in 2D gestrichelter Umriss, in 3D ein Körper). Doppelklick ändert Art, Dicke und Höhe. **Dach** (Einfügen › Dach, Befehl `DACH`/`ROOF`, Leiste „Bau“; auch in 3D): Das Werkzeug fragt zuerst die **Dachneigung** (Grad, gilt für alle Seiten), den Haken **Spitzes Dach** (das Dach läuft bis zum First bzw. zur Spitze) oder statt dessen eine **Dachhöhe** über der Traufe (das Dach wird dort waagerecht abgeschnitten, Plateau), die **Höhe der Traufe** über dem Boden der Etage (wird aus der Decke der Etage vorgeschlagen), **Giebelkanten** und die **Etage**. Danach die Eckpunkte des Dachumrisses (der Traufe) nacheinander anklicken; ein Klick auf den ersten Punkt (oder Enter) erzeugt das Dach. Aus einem Rechteck wird ein Walmdach; beliebige Umrisse (L, T, U, mit Anbauten) bekommen saubere Grate und Kehlen. **Giebelkanten:** Nummern der Kanten (Kante 1 = vom ersten zum zweiten angeklickten Punkt, Kante 2 = vom zweiten zum dritten usw.), z. B. „2, 4“ für die beiden kurzen Seiten eines Rechtecks ergibt ein **Satteldach**; eine Giebelkante ist senkrecht und wird im Plan doppelt gezeichnet. Doppelklick ändert alle Werte. Der Plan zeigt Umriss, Firste, Grate und Kehlen; in 3D ist das Dach eine Fläche mit allen Kanten (Objektfang auf Traufpunkten und Firstpunkten). In der Etagenansicht (Ansicht › Etage…) wird das Dach ausgeblendet, damit man in den Innenraum sieht. Noch nicht enthalten: Dachüberstand, Dachdicke, Gauben, Dachfenster. **Treppen** (Einfügen › Treppe, Befehl `TREPPE`, Leiste „Bau“; auch in 3D): Das Werkzeug fragt **Art** (gerade, zweiläufig mit Viertelpodest L, zweiläufig mit Halbpodest U, Wendeltreppe), **Laufbreite**, **Geschosshöhe**, **Anzahl Steigungen** (0 = automatisch, ca. 175 mm; die oberste Stufe ist der Boden des nächsten Geschosses), **Auftritt**, **Bauweise** (massiv: Blöcke bis zum Boden; frei: dünne Trittstufen mit Stufendicke), **Abbiegen nach links/rechts**, bei U das **Auge** zwischen den Läufen, bei Wendeltreppen **Innenradius** und **Drehwinkel**, und die **Etage**. Bei Etagen wird die Geschosshöhe automatisch bis zum Boden der nächsten Etage vorgeschlagen. Danach den **Antrittspunkt** klicken (Mitte der ersten Stufe, bei Wendeltreppen die Spindelmitte) und die **Laufrichtung** (ORTHO für 90°-Schritte). Im Plan erscheinen die Stufen mit Lauflinie und Pfeil, in 3D ein Körper. Die Statusleiste zeigt Steigung, Auftritt und Schrittmaß (2 × Steigung + Auftritt, ideal 600–640 mm). Doppelklick ändert alle Werte, der Griff am Pfeil dreht die Treppe. **Geländer** (keins, links, rechts oder beidseitig in Laufrichtung, Höhe einstellbar; Handlauf und Pfosten, auch um Podeste und Wendel), **Wangen** (seitliche Treppenholme), **Bruchlinie** (im Plan: Zickzacklinie bei 1 m Schnitthöhe, die Stufen darüber werden gestrichelt) und **Deckendurchbruch** (die Decke der gleichen Etage bekommt automatisch eine Öffnung dort, wo die Treppe über der Kopffreiheit von 2 m liegt; er wird nur geschnitten, wenn die Öffnung vollständig innerhalb der Decke liegt – sonst die Decke größer zeichnen; mit dem Haken *Durchbruch in der Decke darüber* abschaltbar). In der Etagenansicht (Ansicht › Etage…) sieht man auf der Etage darüber den **Durchbruch als Umriss im Boden** und die Treppe, die von unten kommt, **gestrichelt** (nur wenn der Durchbruch eingeschaltet ist). Noch nicht enthalten: gewendelte (verzogene) Stufen im Lauf. **Ansicht › Etage…:** Es öffnet sich ein Fenster; „Gesamt“ zeigt alle Etagen, mit „Etage n“ (das Fenster listet nur die Etagen, in denen Sie Bauteile gezeichnet haben; möglich sind die Etagen 0 bis 15), sehen Sie nur die Wände, Türen, Fenster und Treppen dieser Etage, dazu deren **Boden** (die Decke der Etage darunter bzw. ein Boden dieser Etage); die **Decke über dieser Etage wird ausgeblendet**, damit man in den Innenraum sieht – alle anderen sind ausgeblendet (2D und 3D, auch für Auswahl, Fang und Rahmenwahl) und neue Bauteile entstehen auf dieser Etage. „Gesamt“ zeigt wieder alles. Die Wahl ist nur eine Ansicht und wird nicht gespeichert. **Etagen:** Wand, Tür, Fenster, Durchbruch und Boden/Decke haben im Dialog das Feld **Etage** (Zahl eintippen, 0 = Erdgeschoss). Etage 1 beginnt auf der Oberkante der **Decke über Etage 0**, Etage 2 auf der Decke über Etage 1 usw. – gibt es diese Decke noch nicht, meldet das Programm, dass die Etage noch nicht existiert. Die Decke wählen Sie ebenfalls über die Etage („Decke über Etage n“); ihre Höhe zählt ab dem Boden dieser Etage (Standard 2500 = Wandhöhe). Die zuletzt eingegebene Etage gilt für alle folgenden Bauteile (in 2D und 3D); Türen/Fenster gehören automatisch zur Etage der Wand, auf die sie gesetzt werden. Im Grundriss (2D) liegen alle Etagen übereinander; zur Übersicht lassen sich Ebenen (Layer) ausblenden. **Befehlszeile:** Die Eingabezeile ist immer tippbereit, solange kein Nebenfenster offen ist und Sie nicht in einem anderen Eingabefeld arbeiten.

**Kabelkanäle (Einfügen › Kabelkanal / Kabelkanäle verbinden, Befehle `KANAL`, `KANALVERBINDEN`; ab 1.1.6):** Die Werkzeuge stehen in der neuen Leiste **„Bau:“** (zusammen mit Wand, Tür, Fenster, Wände verbinden und Raum; die Leiste lässt sich wie die anderen verschieben, Ansicht › Werkzeugleisten). Kabelkanäle liegen auf der eigenen Ebene **„CD“** (rot), die automatisch angelegt wird. *Kabelkanal:* Das Werkzeug fragt die **Breite** (in 3D zusätzlich die **Höhe**) und die **Lage der gezeichneten Linie** (Kanalmitte, linke oder rechte Kanalkante, wie bei der Wand) ab; dann die Punkte nacheinander anklicken – jedes Teilstück zwischen zwei Klicks ist ein eigener gerader Kanal (Enter oder Rechtsklick beendet; Koordinaten, Länge und Winkel lassen sich wie bei der Wand tippen). **In 2D** entsteht ein flacher Kanal im Modellbereich, **in der 3D-Ansicht** automatisch ein Körper mit Breite und Höhe auf der Fläche unter der Maus (oder auf der Arbeitsebene). **Schraffur:** wie bei der Wand (keine, schräg 45°, Kreuz oder Vollfläche, Linienabstand einstellbar, Standard 20 mm) – im Dialog vor dem Zeichnen oder nachträglich per **Doppelklick** (dort auch Breite und Höhe; bei Verbindungsstücken nur die Schraffur); nur in 2D. **Wanddurchbruch** (Einfügen › Wanddurchbruch, Befehl `DURCHBRUCH`, in der Leiste „Bau:“): wie ein Fenster, nur ohne Glasscheibe – auf die Wand klicken, die Wand erhält eine offene Lücke mit Laibungslinien; Breite, Höhe und Brüstung per Doppelklick. *Kanäle verbinden:* beide Kanäle nacheinander anklicken – das passende Verbindungsstück wird als **eigenes Bauteil** erzeugt: **Verbinder** (Enden in einer Flucht), **Winkel** (Ecke) oder **T-Stück** (ein Kanal endet seitlich am anderen); die Maße (Breite, Höhe) ergeben sich aus den Kanälen. In 3D müssen beide Kanäle in derselben Ebene liegen. Verbindungsstücke haben keine eigenen Maße; sie werden gelöscht und neu erzeugt. Kanäle lassen sich wie alle Objekte verschieben, drehen, kopieren und löschen; DXF und PDF geben sie als Linien aus.

**Wand oder Raum abbrechen (ab 1.1.4):** **ESC** verwirft die angefangene Wand bzw. den angefangenen Raum, das Werkzeug bleibt aktiv; ein zweites ESC schaltet zurück auf Auswahl.

**Winkelbemaßung (Einfügen › Bemaßung › Winkelbemaßung (3 Punkte) / (2 Linien), Befehle `WINKEL`, `WINKELLINIEN`):** *3 Punkte:* Scheitelpunkt, Punkt auf dem ersten Schenkel, Punkt auf dem zweiten Schenkel, danach die Lage des Maßbogens klicken. *2 Linien:* beide Linien anklicken (der Scheitel ist ihr Schnittpunkt, die angeklickte Seite bestimmt den Schenkel), dann den Maßbogen platzieren. Der Winkelsektor ist der, in dem der Maßbogen liegt – so lassen sich auch Winkel über 180° bemaßen. Griffe für Scheitel, beide Schenkel, Bogen und Text; Schrifthöhe, Pfeil und Nachkommastellen wie bei den anderen Bemaßungen.

**Layer bereinigen:** Im Layerfenster („Layer…“) löscht **Bereinigen** alle Layer, die kein Objekt benutzt – im Projekt über alle Blätter (auch Layout und Blöcke). Layer 0 und der aktive Layer bleiben. Vorher fragt KatieCAD mit der Liste nach. Strg+Z macht es nur für das offene Blatt rückgängig; die anderen Blätter werden sofort gespeichert.

**Layer übernehmen und Vorlage:** Layerfarben gehören zur jeweiligen Zeichnung – ein Block bringt nur den Layernamen mit. Damit du nicht in jeder neuen Zeichnung alles neu einstellen musst, gibt es im Layerfenster drei Knöpfe: **Aus Datei übernehmen…** kopiert die Layer (mit Farbe und Stärke) aus einer anderen Zeichnung oder einem Projekt in die aktuelle; vorhandene Layer bleiben, bei abweichender Farbe/Stärke wirst du einmal gefragt, ob überschrieben werden soll. **Als Vorlage speichern** merkt sich alle Layer der aktuellen Zeichnung für **neue** Zeichnungen (Datei › Neu, neues Projekt); geöffnete oder bestehende Dateien ändern sich nie. **Vorlage zurücksetzen** stellt die Standard-Layer wieder her. Fehlende Layer, die ein Block braucht, werden beim Einfügen automatisch angelegt (Farbe aus der Vorlage bzw. dem Block).

**Schraffur wie in AutoCAD:** Ist nichts markiert, wählst du im Menü Einfügen › Schraffur Muster, Abstand und Winkel und klickst dann direkt in einen umschlossenen Bereich. KatieCAD findet die kleinste Fläche um den Klickpunkt (Linien dürfen sich kreuzen, Kreise, Rechtecke und Polylinien zählen mit) und schraffiert sie. Du kannst nacheinander mehrere Bereiche anklicken; ESC oder Rechtsklick beendet. Ist bereits eine geschlossene Kontur markiert, wird wie bisher diese schraffiert.

**Strecken mit Vorauswahl:** Hast du Objekte vorher mit einem überkreuzenden Fenster (von rechts nach links) markiert, springt **Strecken** (`STR`) gleich zur Basispunkt-Abfrage – das Fenster muss nicht noch einmal aufgezogen werden. Gestreckt werden dann nur die markierten Objekte. Bei anderer Vorauswahl (z. B. Einzelklick) bleibt die Auswahl erhalten und du ziehst nur noch das Fenster auf.

**Wände strecken:** Wände werden wie Polylinien gestreckt: überkreuzendes Fenster so aufziehen, dass es das Wandende (und ggf. die zugehörigen Türen/Fenster) umfasst – die Eckpunkte im Fenster wandern, Türen und Fenster mit Mittelpunkt im Fenster gehen mit. Wände, die nur an einer anderen Wand anliegen (T-Anschluss), bleiben dort nicht automatisch hängen: das Fenster muss auch die angrenzende Wand erfassen, sonst entsteht eine Lücke.

## 5. Projekte und Blätter

Ein **Projekt** ist ein Ordner mit einer Projektdatei (`*.katieprj`), einer Datei
pro Blatt (`Blatt_001.cadjson` …) und einem Ordner `Bloecke` für Blockdateien.

Menü **Projekt**:

- **Projekt erstellen…**: Name und Speicherort wählen. Das erste Blatt wird angelegt.
- **Projekt öffnen… / speichern / schließen / umbenennen… / löschen…**
- **Neues Blatt, Blatt duplizieren, Blatt-Eigenschaften (F2: Name und Einbauort), Blatt löschen**
- **Projekt drucken…**
- **Dokumentation erzeugen / aktualisieren…** und **Listen exportieren…**
  (siehe Abschnitt 9)

In der **Seitenleiste** wechselst du mit einem Klick das Blatt. Das aktuelle Blatt
wird dabei automatisch gespeichert. Doppelklick benennt ein Blatt um. Mit **Strg** oder **Umschalt** + Klick markierst du
mehrere Blätter und kannst sie gemeinsam mit den Pfeiltasten verschieben oder mit „−“ löschen
(beim Markieren mehrerer Blätter bleibt das aktuelle Blatt geöffnet). Rückgängig gilt je Blatt.

Ohne Projekt arbeitest du in einer einzelnen Zeichnung (Menü **Datei**: Neu,
Öffnen, Speichern …).

## 6. Modell, Layout, Rahmen, Druck

- **Modell** (Menü **Ansicht**): die eigentliche Zeichnung in Originalgröße (mm).
- **Layout**: das Papierblatt (z. B. DIN A4 quer). Dort liegen Rahmen, Schriftkopf
  und **Viewports**, das sind Fenster auf das Modell mit eigenem Maßstab.
  Ein Viewport wird mit **Einfügen > Viewport platzieren** angelegt.
- **Einfügen > Rahmen + Schriftkopf…**: setzt Blattrand und Schriftkopf aus einer
  Vorlage. Eigene Schriftköpfe sind normale Zeichnungen (`*.cadjson`) im Ordner
  `title_blocks/`; ihr Nullpunkt ist die untere rechte Ecke des Blattrandes. Felder
  wie `PAGE`, `PAGES`, `SHEET`, `PROJECT`, `DATE`, `SCALE`, `FORMAT` füllen sich
  automatisch. Mit **Projekt > Projekteigenschaften…** trägst du Kunde, Gezeichnet/Geprüft,
  Zeichnungsnummer und den Änderungsindex (4 Zeilen mit Stand, Änderung, Name, Datum) einmal
  ein; sie erscheinen in den Schriftköpfen aller Blätter. Der Titel besteht aus Kunde,
  Projektname und Blattname; das Blattformat folgt dem gewählten Layout-Format. Die
  Feldnamen (z. B. `KUNDE`, `GEZEICHNET`, `REV1_STAND`) stehen in `title_blocks/README.md`.
- **Einfügen > Zeichnung als Schriftkopf-Vorlage speichern…** legt aus einer
  Zeichnung eine neue Vorlage an.
- **Datei > Drucken** (Strg+P) und **Projekt > Projekt drucken…**
  erzeugen ein PDF (mehrere Blätter in einer Datei) oder öffnen die Druckvorschau. Hat ein Blatt **mehrere Layouts** (z. B. A0 und A1), wird jedes Layout auf eine eigene Seite gedruckt – mit gleicher Blattnummer, hintereinander; leere Layouts entfallen.

## 7. Blöcke und Attribute

Ein **Block** ist eine wiederverwendbare Gruppe von Objekten (zum Beispiel ein
Symbol). Menü **Blöcke**:

- **Block erzeugen (B)**: Objekte markieren, `B` drücken, Basispunkt klicken,
  Namen und Speicherort wählen.
- **Block/Gerät einfügen (I)** öffnet den Block-Browser. Doppelklick auf einen Block
  setzt ihn in die Zeichnung. Die Blöcke sind normale Dateien (`*.katieblock`) in
  den Ordnern, die der Browser anzeigt (auch der Projektordner `Bloecke`).
  Über **Ansicht > Block-Browser-Leiste** (oder den Knopf „Als Leiste andocken“) lässt er sich
  links oder rechts an die Zeichenfläche andocken. Die Höhen von Ordnerliste und Vorschau
  änderst du, indem du die dünnen Trennleisten darunter bzw. darüber mit der Maus ziehst
  (die Breite über den Rand zur Zeichnung); alles wird gemerkt.
- **Block auflösen (X)** zerlegt einen Block wieder.
- **Block/Gerät als Datei speichern / aus Datei laden** (ein gemeinsamer Menüeintrag unter Blöcke; der doppelte Eintrag im Elektro-Menü entfällt).
- **Attribut definieren (ATTDEF)**: ein Textfeld im Symbol, dessen Wert je
  eingefügtem Block verschieden ist. Markiere es zusammen mit der Symbolgeometrie
  und erzeuge den Block. Beim Einfügen fragt KatieCAD die Werte ab.
  **Attribute bearbeiten (ATTEDIT)** ändert sie später. Bei Geräten mit sehr vielen Anschlüssen (z. B. SPS-Baugruppen mit 16 Kanälen) wird die Liste im Fenster **scrollbar** (Mausrad oder Leiste rechts), OK und Abbrechen bleiben immer sichtbar.
- **Lesbare Texte beim Drehen:** Texte und Attribute im Block stehen nie auf dem Kopf. Wird der Block so gedreht (z. B. 180°), dass ein Text umgekehrt stünde, dreht KatieCAD den Text um 180° zurück und spiegelt seinen Ankerpunkt – er bleibt lesbar und auf derselben Seite des Symbols. Senkrechte Texte (90° / 270°) bleiben möglich. Dafür ist keine Einstellung nötig; so lassen sich Symbole für Gebäudepläne beliebig drehen, ohne dass Funktionstexte (z. B. das „E“ im Quadrat) unleserlich werden.
- **Varianten (wie in EPLAN):** Ein Block/Gerät kann mehrere Varianten haben – z. B. eine Steckdose in vier Ausrichtungen, jeweils mit passend platzierten Funktionstexten. **Anlegen:** Block mit der ersten Variante erzeugen. Eine weitere Zeichnung (gleicher Basispunkt-Bezug, mit Attribut-Texten wie `IND`) markieren › *Blöcke › Variante zu Block hinzufügen…* › Basispunkt klicken › die **Blockdatei** (`.katieblock`) wählen, zu der die Variante gehört › Variantennamen eingeben (Vorschlag A, B, C …). Gleicher Name ersetzt die Variante. KatieCAD ergänzt die Datei selbst – alle Varianten stehen danach zusammen in dieser einen Datei. **Wählen:** Beim Einfügen und später per Doppelklick bzw. *Attribute bearbeiten* steht oben das Feld **Variante**. Attributwerte, Geräteeinstellungen und Verknüpfungen bleiben beim Wechsel erhalten; frei verschobene Textpositionen der alten Variante werden zurückgesetzt. Zusätzliches Drehen bleibt möglich (Texte nie auf dem Kopf). Bereits platzierte Geräte übernehmen später hinzugefügte Varianten, sobald du ihren Dialog (Doppelklick) öffnest, sofern der Block in der Bibliothek geladen ist (z. B. nach dem Anlegen der Variante oder erneutem Einfügen aus dem Blockbrowser).

### Externe Referenzen (XREF; ab 1.1.7)

Mit einer **Referenz** legst du eine andere Zeichnung unter die aktuelle (z. B. einen Grundriss unter einen Installationsplan), ohne sie zu kopieren. Menü **Blöcke › Externe Referenzen (XREF)…** oder Befehl `XREF` öffnet das Fenster mit allen Referenzen der Zeichnung.

- **Hinzufügen…** (oder `XATTACH`): eine Datei wählen (`*.cadjson`, außerdem `*.dxf` und `*.dwg`) und den Einfügepunkt klicken oder eintippen, wie bei einem Block. Mit Drehen, Skalieren und Verschieben des Objekts passt du Lage und Maßstab an.
- **Ein / Aus** (oder Doppelklick auf die Zeile): schaltet die Referenz an oder aus. Aus = nicht gezeichnet und nicht fangbar.
- **Aktualisieren** liest die Datei neu. Ändert sich die Quelldatei, aktualisiert sich die Referenz auch von selbst.
- **Pfad ändern…** zeigt auf eine andere Datei (z. B. nach dem Verschieben). **Entfernen** löscht die Referenz.
- Die Referenz wird **nur angezeigt und nicht bearbeitet**, aber der Objektfang rastet an ihr ein. Sie lässt sich nicht auflösen. Ausgeblendete Layer der Quelldatei werden nicht übernommen. Wände, Türen, Fenster, Räume und Maße erscheinen so wie in der Quelle.
- Gespeichert wird nur der Pfad (relativ zum Projektordner bzw. zur Datei, wenn möglich; sonst absolut). Fehlt die Datei, steht im Fenster „Datei fehlt“, und du kannst den Pfad ändern. Eine Zeichnung kann sich nicht selbst referenzieren; Referenzen in Referenzen werden bis zu fünf Ebenen tief gelesen.
- Referenzen gibt es im Modellbereich; im Layout erscheinen sie in den Ansichtsfenstern. Sie nehmen nicht an der Elektro-Auswertung (Geräteliste, Querverweise) teil und erscheinen in DXF/DWG und PDF als normale Geometrie.

## 8. Elektro: einen Schaltplan zeichnen

Alle Werkzeuge stehen im Menü **Elektro** und in der Werkzeugleiste.

**Automatische Layer:** Elektro-Objekte landen nicht auf Layer 0, sondern automatisch auf eigenen Layern, die KatieCAD bei Bedarf anlegt: **E_DEVICES** (Geräte), **E_LINES** (Leitungen, Verbindungen, Querverweise), **E_CABLE** (Kabeldefinitionen), **E_CLAMPS** (Klemmen) und **E_PIN** (einzelne Pins, solange sie nicht in einem Gerät zusammengefügt sind; im Gerät gehören sie zu E_DEVICES). Bereits vorhandene Objekte bleiben unverändert; die Layer lassen sich wie alle anderen ein-/ausblenden und umfärben.

### Bausteine

| Baustein | Zweck |
|---|---|
| **Pin** (PIN) | Anschlusspunkt mit Bezeichnung (z. B. `1`, `2`, `A1`). Hier enden Leitungen. |
| **Elektro-Maske** (MASKE) | Beschriftungsfeld eines Geräts: **IND** (Betriebsmittelkennzeichen, z. B. `K1`), **TYP**, **PER** (Benennung). **REF** füllt sich selbst. |
| **Verbindung** (VERBINDUNG) | Ecke, T-Stück oder Kreuzung. Im Dialog hakst du die Richtungen (Nord/West/Ost/Süd) an, in denen eine Leitung angeschlossen wird (mindestens 2), und wählst optional „Mit Punkt“ (= elektrisch verbunden). Der Punkt geht auch beim T-Stück mit 3 Richtungen; eine Kreuzung mit 4 Richtungen ohne Punkt ist nur eine Überkreuzung. |
| **Querverweis** (QV) | Pfeil, der einen Stromweg zu einem anderen Blatt weiterführt. Gleicher Text = zusammengehörig. |
| **Klemme** (KLEMME) | Reihenklemme mit zwei Anschlüssen (oben/unten) und den Feldern IND (Klemmleiste), TYP, PER, NUM (Nummer). |
| **Kabel** (KABEL) | Waagerechte Linie mit Beschriftung. Wo eine senkrechte Leitung sie kreuzt, entsteht automatisch ein Aderstrich (L1, L2, L3, N, PE …), die Bezeichnung ist änderbar. |
| **Koordinatenfeld** (FELD) | Spalten-/Zeilenraster des Blatts, damit Verweise als „Blatt/Spalte/Zeile“ angegeben werden. Im Dialog wählst du **DIN A4** (287 × 164 mm, 6 × 4) oder **DIN A3** (395 × 252,59 mm, 8 × 5) oder gibst eigene Werte ein. |
| **Funktionstext** (FTEXT) | Normaler mehrzeiliger Text auf dem Layer **F-Text** (wird automatisch angelegt). Er beschreibt, wofür die Geräte und Klemmen **hinter** seinem Einfügepunkt da sind. Regel: Ein Gerät/eine Klemme gehört zum nächstliegenden Funktionstext **desselben Blatts**, der **links von ihr (oder direkt darüber)** liegt. Im Klemmenplan steht ein unverändert gleicher Text nur bei der **ersten** Klemme der Leiste. In Geräteliste und Klemmenplan erscheint der Text ganz **rechts** in der Spalte **Funktion** (ohne Funktionstexte entfällt die Spalte). |

### Fertige Symbole

Im Block-Browser (**Blöcke > Block/Gerät einfügen**, Taste `I`) gibt es den Eintrag
**Symbole** (die Symbolbibliothek) mit Grundsymbolen (Kontakte, Taster, Sicherungen,
Schutzschalter, Spulen, Motoren, Bauteile, Messgeräte …). Doppelklick setzt ein
Symbol; Maske und Pins sind schon vorbereitet. Die Liste steht in
`symbols/README.md`.

### Ein Gerät anlegen

1. Zeichne das Symbol (Linien, Rechtecke …) und setze die **Pins** daran.
2. Setze eine **Elektro-Maske** daneben. Wähle die Art: **Hauptgerät** (z. B. Spule)
   oder **Hilfsgerät** (z. B. Hilfskontakt).
3. Markiere Symbol, Pins und Maske **zusammen**. Der Auswahlrahmen muss auch den
   Text der Maske ganz enthalten, denn der liegt links über dem Anker der Maske.
4. **Elektro > Gerät aus Auswahl erstellen…**, Basispunkt klicken, Namen vergeben,
   Haupt-/Hilfsgerät bestätigen. Das Gerät liegt danach als Block vor und wird
   beim Speichern als Datei im Block-Ordner abgelegt.
5. Platzieren kannst du es mit **Block/Gerät einfügen (I)** oder **Elektro > Gerät aus
   Datei laden…**. Beim Einfügen fragt das Programm IND, MAN, TYP, PER und die Pin-Namen
   ab.

Geräte mit **gleichem IND** gehören zusammen: Das Hauptgerät zeigt in REF die
Blätter aller Hilfsgeräte, ein Hilfsgerät zeigt das Hauptgerät. So bekommst du zum
Beispiel eine Spule `K1` auf Blatt 3 und ihre Kontakte `K1` auf den Blättern 5 und 6.
Dabei darf jedes Gerät nur **eine** Maske enthalten. Bei Geräten mit mehreren
Kontakten legst du jeden Kontakt als eigenes Hilfsgerät an.

**Einpolige Darstellung (Zweitdarstellung):** Zeichnest du dasselbe Gerät einmal
mehrpolig (Stromlaufplan) und einmal einpolig (z. B. Übersicht, Verteilerplan), setze
im Dialog des einpoligen Symbols (Gerätemaske, Block, Klemme oder Kabel) das Häkchen
**Einpolige Darstellung**. Ein so markiertes Symbol wird **nirgends mitgezählt**: nicht
in Geräteliste, Stückliste, Klemmenplan, Kabel- und SPS-Liste, nicht im Netz
(Verbindungs- und Anschlusslisten), nicht in Querverweisen/REF, nicht in der
Projektprüfung („Hauptgerät doppelt“) und nicht in der automatischen Nummerierung.
Gib dem einpoligen Symbol dieselbe Kennzeichnung (IND) wie dem mehrpoligen, damit man
sie zuordnen kann. Wichtig: Ein Gerät, das **nur** einpolig gezeichnet ist, taucht in
keiner Liste auf – außer du setzt im Dialog **Projekt › Dokumentation erzeugen / aktualisieren…** das Häkchen **Einpolige Darstellung mit auswerten**. Dann werden einpolige Symbole wie normale Symbole gezählt, nummeriert, geprüft und im Netz berücksichtigt – so lassen sich auch Projekte **rein mit einpoligen Symbolen** auswerten. Zeichnest du dasselbe Gerät mehrpolig **und** einpolig, lass das Häkchen aus, sonst erscheint es doppelt. Die Einstellung gilt je Projekt und wird im Projekt gespeichert.
Ändert sich die Kennzeichnung im mehrpoligen Symbol, ändere sie im einpoligen von Hand mit.

**Polzahl:** Bei eigenen Geräten trägst du sie im selben Dialog im Feld **Polzahl** ein
(z. B. `3` oder `3+N`; das Feld ist aktiv, sobald das Häkchen gesetzt ist). Sie steht genau
so, wie du sie tippst (`3`, `/3` …), über der Kennzeichnung (IND) und lässt sich wie die anderen Maskentexte verschieben.
Symbole aus der Bibliothek „12 Single-pole“ haben stattdessen das Attribut **POLE**
(Strich auf der Leitung mit Zahl); dann erscheint das Feld nicht doppelt.

### Leitungen

- **Automatisch:** Liegen zwei Anschlusspunkte (Pins, Verbindungen, Klemmen,
  Querverweise) genau waagerecht oder senkrecht untereinander und passen ihre
  Richtungen, entsteht die rote Leitung von selbst. Sie verschwindet wieder, wenn
  du einen der Punkte wegnimmst. Ist irgendein Punkt eines zusammenhängenden Leitungsnetzes
  (Leitungen, über Verbindungen verbunden) mit **PE** oder **PEN** beschriftet (Pin-Text,
  Klemmennummer oder Querverweis, Groß-/Kleinschreibung egal), werden **alle** automatischen
  Leitungen dieses Netzes gezeichnet: bei **PE** gestrichelt, bei **PEN** strichpunktiert
  (PEN gewinnt, wenn im Netz beides vorkommt). Geräte verbinden ihre Anschlüsse nicht.
- **Von Hand:** Werkzeug **Leitung zeichnen (LEITUNG)**, dann nacheinander zwei
  Anschlüsse anklicken.
- Setzt du einen Pin, ein Gerät, eine Klemme oder eine Verbindung **auf** eine
  bestehende Leitung, wird die Leitung dort unterbrochen und angeschlossen.
- Doppelklick auf eine Verbindung ändert die Richtungen und den Punkt.

### Blattübergreifend: Querverweise

**Kette über mehrere Blätter:** Du musst nicht `L1.1`, `L1.2` … schreiben. Mit gleichem Namen zeigt ein *abgehender* Pfeil auf den *ankommenden* Pfeil auf dem **nächsten** Blatt, ein *ankommender* auf den *abgehenden* des **vorherigen** Blattes (links nach rechts, in Blattreihenfolge). So läuft `L1` von Blatt 1 über 2 und 3 nach 4, und jeder Pfeil nennt nur seinen Nachbarn. Gibt es in dieser Richtung keinen passenden Partner, werden wie bisher alle anderen Stellen mit diesem Namen angezeigt.

Setze am Ende einer Leitung einen **Querverweis** (Art *abgehend* oder
*ankommend*, Richtung, Text, z. B. `L1`) und auf dem anderen Blatt einen mit
gleichem Text. Das Ziel (Blatt/Spalte/Zeile) erscheint automatisch. Für die Listen
verfolgt KatieCAD den Strompfad über solche Paare hinweg, wenn es genau einen
abgehenden und mindestens einen ankommenden Pfeil mit demselben Text gibt. Ein
Potential wie `L1`, das an vielen Stellen vorkommt, bleibt ein Endpunkt.

**Texte des Querverweises:** Bezeichnung (z. B. `L1`) und Zielangabe (z. B. „(Blatt 6/1/D)“) stehen standardmäßig in einer Zeile nebeneinander und haben Standardhöhen von 2,5 mm und 1,5 mm. Im Querverweis-Dialog (Doppelklick) stellst du beide Höhen getrennt ein. Beide Texte lassen sich außerdem an ihrem gelben Griff verschieben. Mit **Textpositionen zurücksetzen** im Dialog stehen sie wieder in der Standardlage.

**Texte frei verschieben:** Auch bei Klemmen, Masken (IND/MAN/TYP/PER/REF), Kabeln, Pins und Geräteblöcken lassen sich die Beschriftungen verschieben. Markiere das Objekt und ziehe den gelben Griff am jeweiligen Text. Bei einem eingefügten Gerät gilt die Verschiebung nur für dieses eine Exemplar. Im Rechtsklickmenü setzt **Textpositionen zurücksetzen** die Texte wieder in die Standardlage. Die Klemmennummer (NUM) ist seit 1.0.3 mit 1,75 mm besser lesbar.

### Klemmen und Kabel

- Setze die Klemmen nebeneinander. **NUM** zählt beim nächsten Setzen selbst hoch.
  Die Klemmleiste (IND) musst du nur an der ersten Klemme einer Reihe eintragen;
  die Klemmen rechts davon in derselben Reihe übernehmen sie.
- Das **Kabel** setzt du mit zwei Klicks (Anfang, Ende) quer über die senkrechten
  Leitungen. Das Ende lässt sich später am Griff verlängern. CAB ist die Kennung des
  Kabels (z. B. `W1`).

**Werkzeugleiste:** Die Werkzeuge sind Symbole (Zeichnen lila, Elektro rot). Lass die Maus kurz auf einem Symbol ruhen, dann erscheint der Name. Das aktive Werkzeug hat einen helleren Hintergrund.

## 9. Dokumentation erzeugen

**Projekt > Dokumentation erzeugen / aktualisieren…** erstellt als normale
Blätter im Projekt, wahlweise in **DIN A4** oder **DIN A3** (Auswahl im Dialog; bei A3 werden Flächen, Texte und Zeilenhöhen passend skaliert):

- **Deckblatt** und **Inhaltsverzeichnis** (vor den Zeichnungsblättern)
- **Geräteliste**, **Klemmenplan** und **Kabelplan** (dahinter)
- **SPS-Liste** (E/A-Liste aller SPS-Baugruppen: Steuerung, Baugruppe, Platz, Art, Adresse, Datentyp, Symbol, Kommentar, Anschluss, Fundstelle). Als SPS-Baugruppe gilt jeder Block mit dem Attribut `SPS` = `DI`, `DO`, `AI` oder `AO` (die Symbole aus „10 PLC“ haben es). Zusatzfelder trägst du mit **Attribute bearbeiten** ein: `STATION` (Steuerung), `PLATZ` (Steckplatz) und je Kanal `VPn_SYM` (Symbol) und `VPn_KOM` (Kommentar). Die Adresse ist der Pin-Text (z. B. `I0.0`).
- weitere Listen (im Dialog zuschaltbar): **Verbindungsliste** (von/nach mit Kabel und Ader), **Stückliste** (gruppiert nach TYP mit Hersteller, Bestellnummer, Beschreibung und Kennzeichen), **Querverweisliste**, **Potenzialübersicht** (L1, N, PE, +24V … mit allen Anschlüssen), **Steckerübersicht** (Pinbelegung aller Stecker; als Stecker gelten Geräte mit Kennzeichen `X…` oder einem Typ wie „Stecker“/„Buchse“), **Etikettenliste** (Geräte, Klemmen, Kabel zum Beschriften) und **Revisionsübersicht** (aus der Revisionstabelle der Projekteigenschaften)

Im Dialog wählst du die gewünschten Blätter, die Schriftkopf-Vorlage und die
Projektdaten (Anlage, Kunde, Auftragsnummer, Zeichnungsnummer, Firma, gezeichnet /
geprüft von, Revision, Datum), die **Schriftart der Dokumente** (Standard Arial, wählbar z. B. „ISO“) und das Blattformat. Die Berichtsblätter werden bei jedem Lauf komplett
neu erzeugt. Handänderungen darin gehen verloren, deine Zeichnungsblätter bleiben
unverändert.

- **Hersteller (Feld `MAN`):** Die Gerätemaske hat neben IND, TYP und PER das Feld **MAN** (engl. *manufacturer*). Reihenfolge von oben nach unten: **IND, MAN, TYP, PER, REF**. Der Hersteller erscheint in der **Geräteliste** (Spalte *Hersteller*) und in der **Stückliste**: Dort gilt zuerst das MAN-Feld des Geräts, fehlt es, der Hersteller aus dem Bauteilkatalog zum TYP; gleicher Typ von verschiedenen Herstellern steht in getrennten Zeilen. **Auch Klemmen und Kabel** haben das Feld MAN: Bei Klemmen steht es unter IND, TYP und PER rutschen eine Zeile tiefer; beim Kabel steht es zwischen CAB und TYP (CAB rückt nach oben). Das gilt nur, wenn MAN ausgefüllt ist, sonst sehen Klemmen und Kabel aus wie bisher. Der Hersteller erscheint im Klemmenplan, im Kabelplan, in der Zeile der Klemmleiste in der Geräteliste und in der Stückliste. **In den Listen heißen die Spalten verständlich:** *ID* (IND), *Hersteller* (MAN), *Typenbezeichnung* (TYP) und *Leistung* (PER); auf den Zeichnungen bleiben die Kürzel. Ein leeres Feld wird nicht gezeichnet; bereits platzierte Geräte in alten Projekten bleiben unverändert, bis du MAN einträgst (Doppelklick auf das Gerät). **Bestehende Symbole ergänzen:** `python tools/symbole_man_ergaenzen.py` (im Projektordner) fügt allen Masken in `symbols/` das Feld MAN hinzu und ändert sonst nichts; mit `--pruefen` zeigt es nur an, was es ändern würde.
- Die Listen entstehen aus den Masken (IND/MAN/TYP/PER), den Klemmen, den Kabeln und
  den Leitungen dazwischen. Fundstellen stehen als Blatt/Spalte/Zeile.
- **Bauteilkatalog (Projekt › Bauteilkatalog…):** Hier ordnest du jedem TYP Hersteller, Bestellnummer und Beschreibung zu. „Typen aus Zeichnung übernehmen“ trägt alle gefundenen TYP-Werte ein, du musst nur noch die Angaben ergänzen. Die Stückliste übernimmt sie automatisch. Der Katalog liegt in der Projektdatei.
- **Geräte automatisch nummerieren (Projekt › Geräte automatisch nummerieren, Befehl `NUMMERIEREN`):** Geräte, deren Kennzeichen (IND) nur aus einem Präfix besteht (`-K`, `K?`), bekommen die nächste freie Nummer: `-K1`, `-K2` … Die Nummern setzen hinter der höchsten schon vergebenen im ganzen Projekt fort; vergebene Nummern ändern sich nie. Nummeriert wird nur das Hauptsymbol, von oben nach unten und links nach rechts, wahlweise für das ganze Projekt oder nur das aktuelle Blatt. Hilfsteile (Kontakte) werden nicht verändert.
- **Listen exportieren…** (Projekt-Menü): Du wählst die Listen aus (Geräteliste, Klemmenplan, Kabelplan, Verbindungen, Stückliste, …; die Zahl in Klammern ist die Zeilenanzahl) und bekommst **eine .xlsx-Datei mit einem Tabellenblatt je Liste** (fette Kopfzeile, fixiert, Filter gesetzt, Spaltenbreiten angepasst, Zahlenspalten als Zahlen, Bezeichnungen wie `001` bleiben Text). Dafür ist kein Excel und keine Zusatzbibliothek nötig; die Auswahl wird im Projekt gemerkt.
  Im Speichern-Fenster wählst du das **Dateiformat**: Excel (`.xlsx`, ein Tabellenblatt je Liste, Eigenschaften wie oben), OpenDocument-Tabelle (`.ods`, für LibreOffice/OpenOffice, ebenfalls ein Blatt je Liste), OpenDocument-Text (`.odt`, ein Textdokument mit einer Überschrift und Tabelle je Liste) oder CSV (eine Datei je Liste, `<Name>_<Liste>.csv`, Semikolon-getrennt, UTF-8, für Excel).
- **Spalten anpassen:** Kopiere `report_templates/geraete.example.json` und
  benenne sie zu `geraete.json`, `klemmen.json`, `kabel.json` oder `inhalt.json` um.
  Mehr dazu in `report_templates/README.md`.

## 10. Import und Export

- **Datei > Sicherungsdatei (.bak) anlegen** (standardmäßig an): Beim Speichern bleibt die vorherige Version als `<Dateiname>.bak` neben der Datei liegen (eine Generation, wie in AutoCAD). Zum Zurückholen die `.bak`-Datei kopieren und die Endung `.bak` entfernen (oder sie über Öffnen › Alle Dateien laden). **Datei > Automatisch speichern…** legt in einem einstellbaren Abstand (Standard 10 Minuten, 0 = aus) bei ungespeicherten Änderungen eine Sicherung im Konfigurationsordner ab – die Originaldatei wird dabei nie angefasst. Nach einem Absturz fragt KatieCAD beim nächsten Start, ob die Sicherung wiederhergestellt werden soll (als ungespeicherte Zeichnung, bitte anschließend speichern). Bei normalem Beenden oder Speichern wird sie wieder gelöscht.
- **Datei > Import…** liest fremde Dateien ein: DWG, DXF, PDF und Bilder. Das Programm erkennt das Format an der Dateiendung, du wählst die Datei einfach aus. **Datei > Export…** schreibt die Zeichnung als DXF oder DWG; den Dateityp wählst du im Speichern-Dialog. (PDF- und Bildausgabe findest du unter *Drucken*.)
- **Dateien per Doppelklick öffnen:** Der Windows-Installer bietet die Aufgabe „KatieCAD-Dateien (.cadjson, .katieprj) mit KatieCAD öffnen“ (standardmäßig an); unter Linux (.deb) und macOS ist die Zuordnung Teil der Installation. Ein Doppelklick öffnet die Datei in KatieCAD (`.katieprj` als Projekt, `.cadjson` als Einzelzeichnung). Dasselbe geht von der Kommandozeile: `katiecad Zeichnung.cadjson`. Jeder Doppelklick startet ein eigenes Programmfenster.
  schreibt sie. DXF geht direkt. DWG-Import funktioniert ohne Zusatzprogramm (eingebautes `ezdwg`). Wird eine DWG-Datei nicht sauber gelesen,
  speichere sie im Quellprogramm als DXF oder als neueres DWG (R2013/R2018). KatieCAD startet nie von selbst ein externes Programm. **Export DWG** funktioniert seit 1.1.6 ebenfalls ohne Zusatzprogramm (eingebauter Schreiber über `ezdwg`, MIT-lizenziert, Format R2018, bei Bedarf R2000). Der Schreiber kennt nicht alle Elementarten: Ellipsen, Splines und Bogenpolylinien werden als Linien/Bögen übernommen, Schraffuren nur als Umriss, nicht unterstützte Elemente ausgelassen – nach dem Export zeigt KatieCAD, was betroffen war. Für wichtige Abgaben zusätzlich als DXF exportieren und im Zielprogramm prüfen. Es wird kein externes Konverterprogramm benötigt; nur falls du LibreDWG (`dwg2dxf`) selbst installiert hast, nutzt KatieCAD es als Ersatz beim Lesen. **Beim Import** fragt KatieCAD, ob die Datei als *neue Zeichnung* geöffnet oder in die *aktuelle Zeichnung eingefügt* werden soll (bei leerer Zeichnung entfällt die Frage). Danach zoomt die Ansicht auf die Zeichnung (Zoom Grenzen). Zum Testen mit eigenen Dateien: `python tools/dwg_test.py`.
- **Welcher Bereich wird exportiert?** *Export…* nimmt den Bereich, in dem du gerade bist: In der **Modell**-Ansicht den Modellbereich, in einer **Layout**-Ansicht das aktive Layout als Blatt in mm (wie beim Projekt-DXF: Blattrahmen, Titelblock, Ansichtsfenster-Inhalt; das Blatt steht mit seinem Namen darüber). Die Statuszeile nennt den exportierten Bereich.
- PDF: siehe Abschnitt 6.

## 11. Tastenkürzel

| Taste | Funktion |
|---|---|
| Strg+S | Speichern (ohne Nachfrage, wenn die Zeichnung schon eine Datei hat, und im Projekt) |
| Strg+Umschalt+S | Speichern unter |
| Strg+P | Drucken |
| Strg+Z / Strg+Y | Rückgängig / Wiederholen |
| Strg+C / Strg+X / Strg+V | Kopieren / Ausschneiden / Einfügen |
| Strg+Umschalt+C | Kopieren mit Basispunkt |
| Strg+D | Duplizieren (mit Versatz) |
| Strg+A | Alles markieren |
| Entf | Auswahl löschen |
| ESC | Abbrechen / Auswahl aufheben |
| F1 | Fenster mit allen Tastenkürzeln, Maus-Aktionen und Befehlen (scrollbar, mit Suchfeld; auch Hilfe › Tastenkürzel und Befehle) |
| F2 | Blatt-Eigenschaften (Name, Einbauort) |
| F3 / F7 / F8 / F9 | Objektfang / Raster anzeigen / Ortho / Rasterfang |
| F4 | Seitenleiste ein-/ausblenden |
| F11 | Vollbild an / aus |
| Strg+B | Block/Gerät einfügen (Blockauswahl) öffnen |
| Strg+F | Suchen und Ersetzen |
| G | Alles anzeigen (Zoom Grenzen) |
| B / I / BL / X | Block erzeugen / einfügen / Blockauswahl (wie I) / auflösen (in der Eingabezeile) |

Auf dem Mac gilt Cmd statt Strg.

## 12. Tipps und häufige Fragen

- **„Gerät aus Auswahl erstellen“ meldet, die Maske fehle:** Die Maske muss mit
  markiert sein. Ziehe den Rahmen von links nach rechts so groß, dass ihr Text ganz
  darin liegt. Steckt die Maske schon in einem platzierten Block, löse ihn zuerst
  auf (X).
- **Eine Leitung entsteht nicht:** Die Anschlusspunkte müssen exakt untereinander
  oder nebeneinander liegen und ihre Richtungen müssen passen. Schalte den
  Objektfang (F3) ein, um genau zu treffen.
- **In den Listen steht „→ L1“ o. Ä.:** Der Weg endet an einem Querverweis ohne
  eindeutiges Gegenstück (oder an einem Potential wie L1). Das ist gewollt.
- **Klemmen erscheinen ohne Klemmleiste:** Trage IND an der ersten Klemme der Reihe
  ein; die rechts daneben übernehmen sie.
- **Nur ein Dialog gleichzeitig:** Öffnest du einen neuen Dialog, schließt der alte.
- **Sicherung:** Zeichnungsblätter werden beim Blattwechsel automatisch gespeichert.
  Mit Strg+S sicherst du das Projekt jederzeit.

**Linux – Menüleiste:** Unter Linux zeichnet KatieCAD die Menüleiste selbst (Klick öffnet, Klick daneben, ESC oder ein Wechsel in ein anderes Programm schließt; F10 und die Pfeiltasten funktionieren). Wer die Standardmenüs von Tk möchte, startet mit `KATIECAD_NATIVE_MENU=1 python3 main.py`.

## Projekt prüfen / Kontaktspiegel

**Projekt › Projekt prüfen…** prüft alle Zeichnungsblätter: doppelte Hauptgeräte und Kabel, Hilfsteile ohne Hauptgerät,
doppelte Klemmen, Querverweise mit mehr als zwei Vorkommen / ohne Gegenstück / mit gleicher Pfeilart, offene Klemmenanschlüsse.
Doppelklick auf einen Befund springt zur Stelle. Querverweise, die bewusst ohne Gegenstück bleiben (Einspeisung, Übergabe),
im Querverweis-Dialog mit **Übergabe / extern** markieren. Solche Querverweise verweisen nirgendwohin und werden von anderen nicht angesprungen: derselbe Text (z. B. `L1`) darf beliebig oft vorkommen, ohne `L1.1`, `L2.1` … Die Potenzialübersicht führt sie weiterhin auf.

**Kontaktspiegel:** Im Geräte-Dialog (Attribute bearbeiten bzw. Betriebsmittelmaske) unter *Darstellung* wählen:
Referenzliste, Kontaktspiegel rechts vom Symbol oder – für Relais – unterhalb. Die Kontakte werden aus den Hilfsteilen mit
gleichem Kennzeichen ermittelt; Schließer/Öffner/Wechsler aus den Pin-Bezeichnungen (13/14, 21/22, 11/12/14 …).

**Kontaktspiegel verschieben:** Das Gerät markieren – am Kontaktspiegel erscheint ein gelber Griff (oben links). Ziehen verschiebt den Spiegel frei; die Lage bleibt relativ zum Gerät erhalten. Beim Wechsel der Darstellung wird die Position zurückgesetzt.

## Eigenschaften (Strg+1)
**Von Layer (Farbe und Stärke):** In der Leiste „Farbe“ gibt es neben dem Farbfeld den Haken **Von Layer**, und im Farbdialog den Knopf **Von Layer**: Neue Objekte übernehmen dann die Farbe des aktuellen Layers (das Farbfeld zeigt sie an). In der Auswahlliste **Stärke** steht **Von Layer** als erster Eintrag: Die Linienstärke kommt dann vom Layer und ändert sich mit ihm. Auswahl markieren und Stärke/Farbe ändern wirkt auch auf vorhandene Objekte; im Eigenschaften-Fenster (Doppelklick) und in der Eigenschaftenpalette (Strg+1) gibt es dieselbe Auswahl „Von Layer“.

**Layer einer Auswahl ändern:** Objekte markieren und in der Layer-Liste der Werkzeugleiste (neben „Layer verwalten“) einen Layer wählen: Alle markierten Objekte wechseln mit einem Klick auf diesen Layer. Der aktuelle Layer für neue Objekte bleibt dabei unverändert (wie in AutoCAD); ohne Auswahl setzt die Liste den aktuellen Layer. Rückgängig mit Strg+Z. Die Liste zeigt außerdem immer den Layer des angeklickten Objekts (bei gemischter Auswahl *VERSCHIEDEN*); ohne Auswahl und beim Zeichnen steht dort der aktuelle Layer.

Neue Objekte starten standardmäßig mit **Von Layer** – ändert man die Farbe eines Layers, ändern sich alle Objekte darauf mit. Nur wenn du im Farbfeld bewusst eine eigene Farbe wählst, behalten neue Objekte diese. Bereits gezeichnete Objekte mit eigener Farbe stellst du über Auswahl › Eigenschaften › Farbe › „Von Layer“ um.

Bearbeiten › Eigenschaften öffnet ein Fenster für die aktuelle Auswahl – auch gemischt (Linien, Texte, Symbole …): Layer, Farbe (oder „Von Layer“), Linientyp, Linienstärke und – sobald Texte dabei sind – Texthöhe, Winkel und Schriftart. Unterschiedliche Werte zeigt das Feld als *VERSCHIEDEN*; eine Änderung gilt sofort für alle gewählten Objekte.

## Zeichenreihenfolge

Was über was liegt, bestimmt die Reihenfolge, in der die Objekte gezeichnet werden (das zuletzt gezeichnete liegt oben). Objekte wählen, dann **Bearbeiten › Zeichenreihenfolge** (auch im Rechtsklickmenü): **In den Vordergrund**, **Eine Ebene nach vorn**, **Eine Ebene nach hinten** oder **In den Hintergrund**. Die Reihenfolge der gewählten Objekte untereinander bleibt erhalten; im Layout gilt es für die Objekte des Layouts. Rückgängig mit Strg+Z.

## Skalieren und Spiegeln
**Bearbeiten › Skalieren** (Befehl `SKALIEREN`/`SC`, auch im Rechtsklickmenü): Objekte wählen, Enter, Basispunkt klicken, Faktor eingeben (z. B. `2` oder `0,5`). Blöcke werden mit ihrer Größe skaliert; fest dimensionierte Elektro-Elemente (Verbindungen, Querverweise, Masken, Klemmen) behalten ihre Größe und wandern nur an die neue Position.

**Bearbeiten › Spiegeln** (Befehl `SPIEGELN`/`MI`, auch im Rechtsklickmenü): Objekte wählen, Enter, zwei Punkte der Spiegelachse klicken (Vorschau live), dann entscheiden, ob die Originale gelöscht werden. Texte bleiben lesbar (nicht gespiegelt), Blöcke inklusive Pins und Beschriftung werden korrekt gespiegelt und bleiben Geräte.

## Projekt als eine DXF-/DWG-Datei
**Projekt › Projekt als DWG / DXF exportieren…** (Dateityp im Speichern-Dialog) wertet alle Blätter wie beim Drucken aus (Layout mit Rahmen, Schriftfeld und Viewports) und legt sie in einer DXF-Datei nebeneinander ab: 4 Blätter pro Zeile, dann eine neue Zeile. Hat ein Blatt mehrere Layouts, kommt jedes Layout als eigenes Blatt in die Datei (Name „Blatt (Layout)“). Jedes Blatt liegt auf einem eigenen Layer (`Blatt_01` …), dazu `Blattgrenze` und `Blattnamen`.

## Info-Fenster und Log
Hilfe › Info zeigt Logo, Version und Lizenz. Mit **Lizenz** öffnest du den Lizenztext, mit **Log** öffnet sich die Log-Datei (`katiecad-log.txt` im KatieCAD-Einstellungsordner) im Standard-Editor – hilfreich bei Fehlermeldungen. Die Datei der vorherigen Sitzung bleibt als `katiecad-log.txt.old` erhalten.

## Einbauort (Blatt-Eigenschaften)
Mit **F2**, Doppelklick auf ein Blatt oder Rechtsklick > *Blatt-Eigenschaften…* legst du Blattname und **Einbauort** (z. B. „Verteiler UV1“) fest. Der Einbauort gilt automatisch für alle Objekte auf dem Blatt und wird nicht in die Objekte kopiert: Ändert man ihn, ziehen Schriftfeld und Listen sofort nach. Im Schriftkopf füllt ihn ein Attribut mit dem Tag `EINBAUORT` (englisch `PLACE`). In der Geräte-, Klemmen- und Kabelliste erscheint die Spalte *Einbauort* (nur, wenn mindestens ein Blatt einen hat); gleiche Betriebsmittelkennzeichen an verschiedenen Einbauorten zählen als verschiedene Geräte. Berichtsblätter haben keinen Einbauort.

## Klemmenplan: Brücken
Spaltenfolge: Klemmleiste, Einbauort, Typ, **Anschluss oben, Klemme (NUM), Brücke, Anschluss unten**, Blatt/Spalte/Zeile. Klemmen derselben Leiste, die du oben oder unten direkt miteinander verbindest, gelten als Brücke: In der Spalte *Brücke* erscheint eine Linie mit Punkten an den verbundenen Klemmen (überlappende Brücken liegen in getrennten Bahnen). Das Ziel der Verbindung steht dann nur in der ersten Klemme der Brücke, bei den übrigen bleibt die Zelle leer. Die Spalte erscheint nur, wenn mindestens eine Brücke vorhanden ist.

Hängt eine Klemme an einer Potentialschiene (z. B. PE oder N), steht in „Anschluss oben/unten“ nur der Potentialname. Voraussetzung: Im Netz gibt es einen freien Anschlusspunkt oder Querverweis, der genauso heißt wie die Klemme (NUM).

Im Klemmenplan beginnt jede Klemmleiste (je Einbauort) auf einem eigenen Blatt; lange Leisten laufen auf Folgeblätter.
Die Klemmenplan-Blätter heißen nach ihrer Klemmleiste, z. B. „Klemmenplan X1“ (bei Einbauort zuerst: „Klemmenplan +1 -X1“, bei mehreren Blättern einer Leiste: „… X1 2/3“). Das gilt auch im Inhaltsverzeichnis und im Schriftfeld.

Im Dialog **Blatt-Eigenschaften (F2)** legst du außerdem die **Art des Blatts** (Schaltplan, Gestellansicht, Übersicht, Layout oder eigener Text) und eine **Beschreibung** fest. Beides erscheint im Inhaltsverzeichnis; ohne Eintrag gilt „Schaltplan“ bzw. bleibt die Beschreibung leer.

## PDF importieren
**Datei > Import…** (PDF-Datei wählen) liest eine Seite eines PDFs als Vektorgeometrie ein (nicht als Bild). Du wählst die Seite und einen **Maßstabsfaktor** (1 = Papiergröße; für einen Plot 1:50 gibst du 50 ein). Enthält das PDF Layer (wie sie AutoCAD oder BricsCAD mit „Layer in PDF übernehmen“ schreiben), werden daraus KatieCAD-Layer mit denselben Namen; im PDF ausgeblendete Layer bleiben ausgeblendet. Ohne Layer landet alles auf dem Layer „PDF“. Übernommen werden Linien, Polylinien, Rechtecke, Kurven, Kreise, Texte und gefüllte Flächen. Nicht übernommen werden Rasterbilder (z. B. gescannte PDFs), Schraffurmuster, Strichlinientypen und Beschnitt. Texte kommen teils als einzelne Textstücke an. Der Import nutzt nur frei lizenzierte Bibliotheken (pypdf), die Lizenz von KatieCAD (BSD-3-Clause) bleibt unverändert. Zum Ausprobieren: `pip install pypdf` (steht auch in `requirements.txt`).

## Bild importieren
**Datei > Import…** (Bilddatei wählen) fügt ein Foto oder eine Grafik (PNG, JPG, BMP, GIF, TIFF) ein. Das Bild wird in der Zeichnung gespeichert, die Originaldatei wird also nicht mehr gebraucht. Die Größe änderst du am gelben Eckgriff oder mit **Skalieren**; verschieben, drehen und spiegeln gehen wie bei anderen Objekten. Große Bilder werden auf höchstens 2400 Pixel Kantenlänge verkleinert. Im PDF-Export erscheint das Bild, beim DXF-Export wird die Bilddatei neben die DXF-Datei geschrieben. Der Projekt-DXF-Export enthält keine Bilder.

Hinweis: Beim PDF-Export (Drucken als PDF) werden die KatieCAD-Layer als PDF-Layer mitgeschrieben. Solche PDFs kannst du in PDF-Programmen layerweise ein- und ausblenden und in KatieCAD wieder mit denselben Layernamen importieren.
