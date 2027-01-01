' Musik: die "Ode an die Freude" (Beethoven) in drei Stimmen
TITEL "Musik"
FENSTER 50, 10
CURSOR AUS
LEERE
DRUCKE "Ode an die Freude - Ludwig van Beethoven"
DRUCKE
M$ = "T110 O4 L4 V45 W1 E E F G G F E D C C D E E. D8 D2 E E F G G F E D C C D E D. C8 C2"
B$ = "T110 O3 L2 V30 W0 C G C G A F C G C G C G A F G C"
R$ = "T110 O2 L1 V25 W2 C C F C C C F C"
SPIELE M$, B$, R$
SOLANGE SPIELT
  POSITION 1, 4 : DRUCKE "Es spielt ... "; GANZ(ZEIT) REST 10
  WARTE 200
ENDE SOLANGE
DRUCKE : DRUCKE "Fertig."
