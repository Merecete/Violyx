' Graphics: a ball bounces through a picture of shapes
' Also runs as machine code: in the menu of Write "Compile BASIC to .vpk"
TITLE "Graphics"
SCREEN 80, 25
CURSOR OFF
GRAPHICS
' the ball: drawn once on colour 0 (it becomes transparent), then taken as a picture
CIRCLE 6, 6, 6, RGB(255, 80, 160), 1
CIRCLE 4, 4, 2, 15, 1
GETIMAGE 1, 0, 0, 12, 12
' the sky, the sun, the mountains
RECT 0, 0, WIDTH - 1, HEIGHT - 1, RGB(20, 0, 60), 1
CIRCLE WIDTH - 50, 40, 22, RGB(255, 200, 0), 1
TRIANGLE 0, HEIGHT - 30, 90, 60, 180, HEIGHT - 30, RGB(90, 40, 160), 1
TRIANGLE 120, HEIGHT - 30, 220, 80, WIDTH - 1, HEIGHT - 30, RGB(140, 60, 200), 1
RECT 0, HEIGHT - 30, WIDTH - 1, HEIGHT - 1, RGB(40, 140, 60), 1
LOCATE 2, 1 : PRINT "Esc ends";
X = 20 : Y = 20 : DX = 3 : DY = 0
DO
  DY = DY + 0.6
  X = X + DX : Y = Y + DY
  IF X < 0 OR X > WIDTH - 13 THEN DX = -DX : X = X + DX
  IF Y > HEIGHT - 43 THEN
    Y = HEIGHT - 43 : DY = -DY * 0.85
    IF ABS(DY) < 2 THEN DY = -9
    SOUND 220, 30, 30, 1
  END IF
  SPRITE 1, X, Y
  SHOW
  WAIT 20
LOOP
