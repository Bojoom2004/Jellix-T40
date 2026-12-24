/* act_args.h — запись в лог ВСЕХ argv и PATH (T39 п.5: по логу узнаем, КАК SD-меню запускает приложения/эмулятор).
 * Включать после <stdio.h>, <stdlib.h>, <string.h>. log — функция записи строки в лог (fopen "a"/fclose). */
#ifndef ACT_ARGS_H
#define ACT_ARGS_H
static __attribute__((unused)) void act_log_args(void (*log)(const char *line), int argc, const char **argv)
{
    char t[320];
    int i;
    const char *p;
    sprintf(t, "args: argc=%d", argc);
    log(t);
    for (i = 0; i < argc && i < 32; i++)
    {
        /* каждый argv[i] в кавычках; длинные обрезаются до 250 знаков */
        snprintf(t, sizeof t, "args: argv[%d]=\"%.250s\"", i, (argv && argv[i]) ? argv[i] : "(null)");
        log(t);
    }
    log("args: about to getenv(\"PATH\") (getenv (7,25) нет в таблице прошивки; если лог оборвётся тут — вызов недоступен)");
    p = getenv("PATH");
    snprintf(t, sizeof t, "args: PATH=%s%.250s%s", p ? "\"" : "", p ? p : "(null)", p ? "\"" : "");
    log(t);
}
#endif
