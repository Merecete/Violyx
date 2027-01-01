' Music: the "Ode to Joy" (Beethoven) in three voices
TITLE "Music"
SCREEN 50, 10
CURSOR OFF
CLS
PRINT "Ode to Joy - Ludwig van Beethoven"
PRINT
M$ = "T110 O4 L4 V45 W1 E E F G G F E D C C D E E. D8 D2 E E F G G F E D C C D E D. C8 C2"
B$ = "T110 O3 L2 V30 W0 C G C G A F C G C G C G A F G C"
R$ = "T110 O2 L1 V25 W2 C C F C C C F C"
PLAY M$, B$, R$
WHILE PLAYING
  LOCATE 1, 4 : PRINT "Playing ... "; INT(TIMER) MOD 10
  WAIT 200
WEND
PRINT : PRINT "Done."
