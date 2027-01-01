' Wetter: die Temperatur jetzt, aus dem Internet (Open-Meteo, ohne Anmeldung)
TITEL "Wetter"
FENSTER 60, 10
LEERE
FRAGE "Breite und Länge (z. B. 52.52, 13.41 für Berlin)"; B, L
A$ = "https://api.open-meteo.com/v1/forecast?latitude=" + TEXT$(B) + "&longitude=" + TEXT$(L)
A$ = A$ + "&current=temperature_2m,wind_speed_10m"
DRUCKE "Frage nach ..."
T$ = HOLE$(A$)
WENN NETZSTATUS <> 200 DANN
  DRUCKE "Das ging nicht: "; NETZFEHLER$
  ENDE
ENDE WENN
DRUCKE "Temperatur: "; JSON$(T$, "current.temperature_2m"); " Grad"
DRUCKE "Wind:       "; JSON$(T$, "current.wind_speed_10m"); " km/h"
DRUCKE "Zeit (UTC): "; JSON$(T$, "current.time")
