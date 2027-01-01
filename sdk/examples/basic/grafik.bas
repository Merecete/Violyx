' Grafik: ein Ball springt durch ein Bild aus Formen
' Läuft auch als Maschinencode: im Menü von Schreiben "BASIC als .vpk übersetzen"
TITEL "Grafik"
FENSTER 80, 25
CURSOR AUS
GRAFIK
' der Ball: einmal auf Farbe 0 gezeichnet (sie wird durchsichtig), dann als Bild genommen
KREIS 6, 6, 6, RGB(255, 80, 160), 1
KREIS 4, 4, 2, 15, 1
NIMMBILD 1, 0, 0, 12, 12
' der Himmel, die Sonne, die Berge
RECHTECK 0, 0, BREITE - 1, HOEHE - 1, RGB(20, 0, 60), 1
KREIS BREITE - 50, 40, 22, RGB(255, 200, 0), 1
DREIECK 0, HOEHE - 30, 90, 60, 180, HOEHE - 30, RGB(90, 40, 160), 1
DREIECK 120, HOEHE - 30, 220, 80, BREITE - 1, HOEHE - 30, RGB(140, 60, 200), 1
RECHTECK 0, HOEHE - 30, BREITE - 1, HOEHE - 1, RGB(40, 140, 60), 1
POSITION 2, 1 : DRUCKE "Esc beendet";
X = 20 : Y = 20 : DX = 3 : DY = 0
WIEDERHOLE
  DY = DY + 0.6
  X = X + DX : Y = Y + DY
  WENN X < 0 ODER X > BREITE - 13 DANN DX = -DX : X = X + DX
  WENN Y > HOEHE - 43 DANN
    Y = HOEHE - 43 : DY = -DY * 0.85
    WENN ABS(DY) < 2 DANN DY = -9
    TON 220, 30, 30, 1
  ENDE WENN
  FIGUR 1, X, Y
  ZEIGE
  WARTE 20
SCHLEIFE
