/* act_libs.h — общий lib_init для jlx_main_act.c и jlxtest5.c. Включать ПОСЛЕ include_case.h.
 *
 * ПУТИ БЕРУТСЯ У ШТАТНОГО setting.app (дизассемблер main @0x6700bac0, logs T35/setting_main_prologue.dis); результат T35 на железе:
 * dlopen по голым именам ("applib.so") даёт 0, с этими путями hello_gui_abs_67 прошёл applib_init=1.
 * Порядок и флаг (RTLD_LAZY = 1, ucos/dlfcn.h:29) — как у setting. gui.so и apconfig.so у setting тоже без пути. */
#ifndef ACT_LIBS_H
#define ACT_LIBS_H
#define ACT_NLIBS 6
static const char *const act_libname[ACT_NLIBS] = {
    "/mnt/diska/lib/applib.so", "/mnt/diska/lib/commonui/commonui.so", "/mnt/diska/lib/fusion.so",
    "gui.so", "/mnt/diska/lib/style.so", "apconfig.so"
};
static void *act_lib[ACT_NLIBS];

/* log (может быть NULL) получает строки "dlopen[i] имя -> 0x..." после КАЖДОГО вызова. false при первом нуле. */
static bool act_lib_init(void (*log)(const char *msg))
{
    int i;
    char t[160];
    for (i = 0; i < ACT_NLIBS; i++)
    {
        act_lib[i] = dlopen(act_libname[i], RTLD_LAZY);
        if (log) { sprintf(t, "dlopen[%d] %s -> 0x%x", i, act_libname[i], (unsigned int)(unsigned long)act_lib[i]); log(t); }
        if (act_lib[i] == NULL) return false;
    }
    return true;
}
static void act_lib_deinit(void)
{
    int i;
    for (i = ACT_NLIBS - 1; i >= 0; i--)
        if (act_lib[i] != NULL) { dlclose(act_lib[i]); act_lib[i] = NULL; }
}
#endif
