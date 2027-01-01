' Data: a table in the program with DATA and READ
TITLE "Planets"
SCREEN 60, 14
CLS
PRINT "Planet", "Distance (M km)", "Moons"
PRINT STRING$(50, "-")
FOR I = 1 TO 8
  READ Name$, Distance, Moons
  PRINT Name$, Distance, Moons
NEXT I
PRINT
RESTORE
READ Name$ : PRINT "The first one is "; Name$; " again."
DATA Mercury, 58, 0, Venus, 108, 0, Earth, 150, 1, Mars, 228, 2
DATA Jupiter, 778, 95, Saturn, 1433, 146, Uranus, 2872, 28, Neptune, 4495, 16
