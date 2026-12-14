' Guess the number: Violyx thinks of a number, you guess
TITLE "Guess the number"
DO
  CLS
  COLOR 14
  PRINT "I am thinking of a number from 1 to 100."
  COLOR 15
  Number = RANDOM(100)
  Tries = 0
  DO
    INPUT "Your guess"; Guess
    Tries = Tries + 1
    IF Guess < Number THEN
      PRINT "Too small."
    ELSEIF Guess > Number THEN
      PRINT "Too big."
    END IF
  LOOP UNTIL Guess = Number
  COLOR RGB(90, 230, 120)
  PRINT "Right! You needed "; Tries; " tries."
  COLOR 15
  PRINT "Once more? (y/n)"
  A$ = WAITKEY$
LOOP WHILE A$ = "y" OR A$ = "Y"
PRINT "Bye!"
