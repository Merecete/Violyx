' Uhr: die Zeit, mehrmals in der Sekunde neu gezeichnet
TITEL "Uhr"
FENSTER 40, 9
CURSOR AUS
LEERE
WIEDERHOLE
  FARBE 9
  RAHMEN 1, 1, SPALTEN, ZEILEN
  T$ = UHRZEIT$
  FARBE 15
  POSITION GANZ((SPALTEN - 8) / 2) + 1, 3
  DRUCKE T$;
  FARBE 14
  POSITION GANZ((SPALTEN - 10) / 2) + 1, 5
  DRUCKE DATUM$;
  ' ein Balken für die Sekunden
  S = WERT(RECHTS$(T$, 2))
  Balken = 3 + GANZ(S * (SPALTEN - 6) / 59)
  FARBE RGB(200, 80, 255)
  FÜLLE 3, 7, Balken, 7, ZEICHEN$(220)
  R = SPALTEN - 2
  WENN Balken < R DANN FÜLLE Balken + 1, 7, R, 7, " "
  WARTE 250
SCHLEIFE
