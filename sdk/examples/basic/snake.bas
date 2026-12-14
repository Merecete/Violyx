' Snake: die Pfeiltasten lenken, Futter macht die Schlange länger
TITEL "Snake"
FENSTER 48, 20
CURSOR AUS
FELD SX(400), SY(400)
Rekord = 0
WIEDERHOLE
  Breite = SPALTEN : Hoehe = ZEILEN - 1
  FARBE 15, 0
  LEERE
  FARBE 9
  RAHMEN 1, 1, Breite, Hoehe
  Laenge = 4
  FÜR I = 0 BIS Laenge - 1
    SX(I) = 10 - I : SY(I) = GANZ(Hoehe / 2)
  WEITER I
  DX = 1 : DY = 0 : Punkte = 0
  NeuesFutter
  Tot = 0
  WIEDERHOLE
    T$ = TASTE$
    WENN T$ = "LINKS" UND DX = 0 DANN DX = -1 : DY = 0
    WENN T$ = "RECHTS" UND DX = 0 DANN DX = 1 : DY = 0
    WENN T$ = "HOCH" UND DY = 0 DANN DX = 0 : DY = -1
    WENN T$ = "RUNTER" UND DY = 0 DANN DX = 0 : DY = 1
    NX = SX(0) + DX : NY = SY(0) + DY
    WENN NX <= 1 ODER NX >= Breite DANN Tot = 1
    WENN NY <= 1 ODER NY >= Hoehe DANN Tot = 1
    FÜR I = 0 BIS Laenge - 2
      WENN SX(I) = NX UND SY(I) = NY DANN Tot = 1
    WEITER I
    WENN NICHT Tot DANN
      WENN NX = FX UND NY = FY DANN
        Laenge = Laenge + 1 : Punkte = Punkte + 10
        TON 880, 60
        NeuesFutter
      SONST
        SETZE SX(Laenge - 1), SY(Laenge - 1), " "
      ENDE WENN
      FÜR I = Laenge - 1 BIS 1 SCHRITT -1
        SX(I) = SX(I - 1) : SY(I) = SY(I - 1)
      WEITER I
      SX(0) = NX : SY(0) = NY
      SETZE SX(1), SY(1), "o", RGB(60, 200, 90)
      SETZE NX, NY, "@", RGB(150, 255, 160)
      FARBE 15
      POSITION 2, Hoehe + 1
      DRUCKE "Punkte: "; Punkte; "   Rekord: "; Rekord;
      ' ruhig anfangen, mit den Punkten schneller;
      ' Zellen sind fast doppelt so hoch wie breit
      Tempo = 200 - MIN(Punkte / 4, 80)
      WENN DY <> 0 DANN Tempo = Tempo * 1.7
      WARTE Tempo
    ENDE WENN
  SCHLEIFE BIS Tot
  TON 180, 400
  WENN Punkte > Rekord DANN Rekord = Punkte
  FARBE 15, RGB(160, 40, 80)
  POSITION GANZ(Breite / 2) - 7, GANZ(Hoehe / 2)
  DRUCKE "  Game over!  ";
  POSITION GANZ(Breite / 2) - 9, GANZ(Hoehe / 2) + 1
  DRUCKE " Nochmal? (j/n) ";
  WIEDERHOLE
    A$ = KLEIN$(WARTETASTE$)
  SCHLEIFE BIS A$ = "j" ODER A$ = "n" ODER A$ = "ESC"
SCHLEIFE SOLANGE A$ = "j"
ENDE

' ein neues Futter an einer freien Stelle
PROZEDUR NeuesFutter
  WIEDERHOLE
    FX = ZUFALL(2, Breite - 1) : FY = ZUFALL(2, Hoehe - 1)
    Frei = 1
    FÜR I = 0 BIS Laenge - 1
      WENN SX(I) = FX UND SY(I) = FY DANN Frei = 0
    WEITER I
  SCHLEIFE BIS Frei
  SETZE FX, FY, ZEICHEN$(4), RGB(255, 90, 160)
ENDE PROZEDUR
