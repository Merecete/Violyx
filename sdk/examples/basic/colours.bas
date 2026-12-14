' Colours: the 256 colours of Violyx
TITLE "Colours"
SCREEN 70, 18
CLS
PRINT "The 16 Violyx colours 0 to 15 follow the colour scheme:"
FOR I = 0 TO 15
  COLOR 15, I
  PRINT " "; I; " ";
NEXT I
COLOR 15, 0
PRINT
PRINT
PRINT "The colours 16 to 255 are fixed:"
FOR I = 16 TO 255
  COLOR 0, I
  PRINT "  ";
  IF (I - 15) MOD 30 = 0 THEN PRINT
NEXT I
COLOR 15, 0
PRINT
PRINT "RGB(255, 128, 0) is colour "; RGB(255, 128, 0); "."
