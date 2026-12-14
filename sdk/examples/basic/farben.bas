' Farben: die 256 Farben von Violyx
TITEL "Farben"
FENSTER 70, 18
LEERE
DRUCKE "Die 16 Violyx-Farben 0 bis 15 folgen dem Farbschema:"
FÜR I = 0 BIS 15
  FARBE 15, I
  DRUCKE " "; I; " ";
WEITER I
FARBE 15, 0
DRUCKE
DRUCKE
DRUCKE "Die Farben 16 bis 255 sind fest:"
FÜR I = 16 BIS 255
  FARBE 0, I
  DRUCKE "  ";
  WENN (I - 15) REST 30 = 0 DANN DRUCKE
WEITER I
FARBE 15, 0
DRUCKE
DRUCKE "RGB(255, 128, 0) ist Farbe "; RGB(255, 128, 0); "."
