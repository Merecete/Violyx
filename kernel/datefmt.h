/* Dates as people write them, with the month as a short word:
 *   English  1st Dec. 2026      German  01. Dez. 2026
 * Used by the menu bar, Clock, Calendar and the Console (date and time stay as before). */
#pragma once
static inline void date_fmt(char *o, int n, int y, int m, int d, int en) {
    static const char *const me[12] = {"Jan.", "Feb.", "Mar.", "Apr.", "May",  "Jun.",
                                       "Jul.", "Aug.", "Sep.", "Oct.", "Nov.", "Dec."};
    static const char *const md[12] = {"Jan.", "Feb.", "M\xC3\xA4r.", "Apr.", "Mai",  "Jun.",
                                       "Jul.", "Aug.", "Sep.",         "Okt.", "Nov.", "Dez."};
    if (m < 1 || m > 12)
        m = 1;
    if (en) {
        const char *suf = (d % 100 >= 11 && d % 100 <= 13) ? "th"
                          : d % 10 == 1                    ? "st"
                          : d % 10 == 2                    ? "nd"
                          : d % 10 == 3                    ? "rd"
                                                           : "th";
        ksnprintf(o, n, "%d%s %s %d", d, suf, me[m - 1], y);
    } else
        ksnprintf(o, n, "%02d. %s %d", d, md[m - 1], y);
}
/* characters on the screen (UTF-8: continuation bytes do not count) */
static inline int date_width(const char *s) {
    int w = 0;
    for (; *s; s++)
        w += ((unsigned char)*s & 0xC0) != 0x80;
    return w;
}
