' Daten: eine Tabelle im Programm mit DATEN und LIES
TITEL "Planeten"
FENSTER 60, 14
LEERE
DRUCKE "Planet", "Abstand (Mio. km)", "Monde"
DRUCKE STRING$(50, "-")
FÜR I = 1 BIS 8
  LIES Name$, Abstand, Monde
  DRUCKE Name$, Abstand, Monde
WEITER I
DRUCKE
ZURÜCKSETZEN
LIES Name$ : DRUCKE "Der erste ist wieder "; Name$; "."
DATEN Merkur, 58, 0, Venus, 108, 0, Erde, 150, 1, Mars, 228, 2
DATEN Jupiter, 778, 95, Saturn, 1433, 146, Uranus, 2872, 28, Neptun, 4495, 16
