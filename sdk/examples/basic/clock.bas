' Clock: the time, drawn again several times a second
TITLE "Clock"
SCREEN 40, 9
CURSOR OFF
CLS
DO
  COLOR 9
  BOX 1, 1, COLS, ROWS
  T$ = TIME$
  COLOR 15
  LOCATE INT((COLS - 8) / 2) + 1, 3
  PRINT T$;
  COLOR 14
  LOCATE INT((COLS - 10) / 2) + 1, 5
  PRINT DATE$;
  ' a bar for the seconds
  S = VAL(RIGHT$(T$, 2))
  Last = 3 + INT(S * (COLS - 6) / 59)
  COLOR RGB(200, 80, 255)
  FILL 3, 7, Last, 7, CHR$(220)
  IF Last < COLS - 2 THEN FILL Last + 1, 7, COLS - 2, 7, " "
  WAIT 250
LOOP
