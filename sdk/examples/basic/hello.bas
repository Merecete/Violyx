' Hello: text, colours and a question
' F8 in Write starts the program, Esc closes the window.
TITLE "Hello"
CLS
COLOR 14
PRINT "Welcome to Violyx BASIC!"
COLOR 15
PRINT
INPUT "What is your name"; Name$
PRINT
FOR I = 1 TO 6
  COLOR RGB(255 - I * 30, 80 + I * 25, 255)
  PRINT SPACE$(I * 2); "Hello, "; Name$; "!"
NEXT I
COLOR 15
PRINT
PRINT "Today is "; DATE$; ", it is "; TIME$; "."
