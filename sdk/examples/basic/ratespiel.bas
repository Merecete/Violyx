' Ratespiel: Violyx denkt sich eine Zahl aus, du rätst
TITEL "Ratespiel"
WIEDERHOLE
  LEERE
  FARBE 14
  DRUCKE "Ich denke mir eine Zahl von 1 bis 100."
  FARBE 15
  Zahl = ZUFALL(100)
  Versuche = 0
  WIEDERHOLE
    FRAGE "Dein Tipp"; Tipp
    Versuche = Versuche + 1
    WENN Tipp < Zahl DANN
      DRUCKE "Zu klein."
    SONSTWENN Tipp > Zahl DANN
      DRUCKE "Zu groß."
    ENDE WENN
  SCHLEIFE BIS Tipp = Zahl
  FARBE RGB(90, 230, 120)
  DRUCKE "Richtig! Du hast "; Versuche; " Versuche gebraucht."
  FARBE 15
  DRUCKE "Noch einmal? (j/n)"
  A$ = WARTETASTE$
SCHLEIFE SOLANGE A$ = "j" ODER A$ = "J"
DRUCKE "Tschüss!"
