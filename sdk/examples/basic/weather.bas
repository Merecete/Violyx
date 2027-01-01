' Weather: the temperature now, from the internet (Open-Meteo, no sign-up)
TITLE "Weather"
SCREEN 60, 10
CLS
INPUT "Latitude and longitude (e.g. 51.51, -0.13 for London)"; B, L
A$ = "https://api.open-meteo.com/v1/forecast?latitude=" + STR$(B) + "&longitude=" + STR$(L)
A$ = A$ + "&current=temperature_2m,wind_speed_10m"
PRINT "Asking ..."
T$ = GET$(A$)
IF NETSTATUS <> 200 THEN
  PRINT "That did not work: "; NETERROR$
  END
END IF
PRINT "Temperature: "; JSON$(T$, "current.temperature_2m"); " degrees"
PRINT "Wind:        "; JSON$(T$, "current.wind_speed_10m"); " km/h"
PRINT "Time (UTC):  "; JSON$(T$, "current.time")
