' Hallo: Text, Farben und eine Frage
' F8 in Schreiben startet das Programm, Esc schließt das Fenster.
TITEL "Hallo"
LEERE
FARBE 14
DRUCKE "Willkommen bei Violyx-BASIC!"
FARBE 15
DRUCKE
FRAGE "Wie heißt du"; Name$
DRUCKE
FÜR I = 1 BIS 6
  FARBE RGB(255 - I * 30, 80 + I * 25, 255)
  DRUCKE LEER$(I * 2); "Hallo, "; Name$; "!"
WEITER I
FARBE 15
DRUCKE
DRUCKE "Heute ist der "; DATUM$; ", es ist "; UHRZEIT$; " Uhr."
