/* basic.h: the BASIC compiler (basic.c) for the driver of cc. BSD-3-Clause, (c) 2026-2027 Merecete */
typedef struct {
    int cols, rows;           /* SCREEN at the start of the program, or 0 */
    const char *title, *icon; /* TITLE and ICON there, or 0 */
    const char *version, *author; /* VERSION and AUTOR there, or 0 */
    int net;                  /* it uses HOLE$ or SENDE$ (HTTPS) */
} bas_info;
/* a BASIC program (n bytes, changed) into assembly for vas: 0, or the line of an error (*msg says
   which; 1 if there is no line) */
int bas_compile(char *src, long n, int english, char **out, const char **msg, bas_info *info);
