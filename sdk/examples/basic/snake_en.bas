' Snake: the arrow keys steer, food makes the snake longer
TITLE "Snake"
SCREEN 48, 20
CURSOR OFF
DIM SX(400), SY(400)
Best = 0
DO
  Wide = COLS : High = ROWS - 1
  COLOR 15, 0
  CLS
  COLOR 9
  BOX 1, 1, Wide, High
  Length = 4
  FOR I = 0 TO Length - 1
    SX(I) = 10 - I : SY(I) = INT(High / 2)
  NEXT I
  DX = 1 : DY = 0 : Score = 0
  NewFood
  Dead = 0
  DO
    K$ = INKEY$
    IF K$ = "LEFT" AND DX = 0 THEN DX = -1 : DY = 0
    IF K$ = "RIGHT" AND DX = 0 THEN DX = 1 : DY = 0
    IF K$ = "UP" AND DY = 0 THEN DX = 0 : DY = -1
    IF K$ = "DOWN" AND DY = 0 THEN DX = 0 : DY = 1
    NX = SX(0) + DX : NY = SY(0) + DY
    IF NX <= 1 OR NX >= Wide THEN Dead = 1
    IF NY <= 1 OR NY >= High THEN Dead = 1
    FOR I = 0 TO Length - 2
      IF SX(I) = NX AND SY(I) = NY THEN Dead = 1
    NEXT I
    IF NOT Dead THEN
      IF NX = FX AND NY = FY THEN
        Length = Length + 1 : Score = Score + 10
        SOUND 880, 60
        NewFood
      ELSE
        PLOT SX(Length - 1), SY(Length - 1), " "
      END IF
      FOR I = Length - 1 TO 1 STEP -1
        SX(I) = SX(I - 1) : SY(I) = SY(I - 1)
      NEXT I
      SX(0) = NX : SY(0) = NY
      PLOT SX(1), SY(1), "o", RGB(60, 200, 90)
      PLOT NX, NY, "@", RGB(150, 255, 160)
      COLOR 15
      LOCATE 2, High + 1
      PRINT "Score: "; Score; "   Best: "; Best;
      ' slow at first, faster with the score;
      ' cells are almost twice as tall as wide
      Speed = 200 - MIN(Score / 4, 80)
      IF DY <> 0 THEN Speed = Speed * 1.7
      WAIT Speed
    END IF
  LOOP UNTIL Dead
  SOUND 180, 400
  IF Score > Best THEN Best = Score
  COLOR 15, RGB(160, 40, 80)
  LOCATE INT(Wide / 2) - 7, INT(High / 2)
  PRINT "  Game over!  ";
  LOCATE INT(Wide / 2) - 9, INT(High / 2) + 1
  PRINT " Once more? (y/n) ";
  DO
    A$ = LCASE$(WAITKEY$)
  LOOP UNTIL A$ = "y" OR A$ = "n" OR A$ = "esc"
LOOP WHILE A$ = "y"
END

' new food at a free place
SUB NewFood
  DO
    FX = RANDOM(2, Wide - 1) : FY = RANDOM(2, High - 1)
    Free = 1
    FOR I = 0 TO Length - 1
      IF SX(I) = FX AND SY(I) = FY THEN Free = 0
    NEXT I
  LOOP UNTIL Free
  PLOT FX, FY, CHR$(4), RGB(255, 90, 160)
END SUB
