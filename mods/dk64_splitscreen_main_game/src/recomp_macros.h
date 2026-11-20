#ifndef SPLITSCREEN_RECOMP_MACROS_H
#define SPLITSCREEN_RECOMP_MACROS_H

/* Mirrors the section-attribute conventions the recompiler tooling looks for
 * (see lib/N64ModernRuntime/N64Recomp/include/recompiler/context.h). Patches
 * for the base game define their own copy of the patch/export/event macros in
 * patches/patches.h; mods need the same plus the hook/callback variants that
 * only mods use. */

#define RECOMP_EXPORT __attribute__((section(".recomp_export")))
#define RECOMP_PATCH __attribute__((section(".recomp_patch")))
#define RECOMP_FORCE_PATCH __attribute__((section(".recomp_force_patch")))

/* Runs before the original function's body. */
#define RECOMP_HOOK(name) __attribute__((section(".recomp_hook." name)))
/* Runs at each return point of the original function. */
#define RECOMP_HOOK_RETURN(name) __attribute__((section(".recomp_hook_return." name)))
/* Subscribes to an event declared (via RECOMP_DECLARE_EVENT) by another mod
 * or by the base game itself ("*" is the reserved base-game dependency id). */
#define RECOMP_CALLBACK(mod, event) __attribute__((section(".recomp_callback." mod ":" event)))

#define RECOMP_DECLARE_EVENT(func) \
    _Pragma("GCC diagnostic push") \
    _Pragma("GCC diagnostic ignored \"-Wunused-parameter\"") \
    __attribute__((noinline, weak, used, section(".recomp_event"))) void func {} \
    _Pragma("GCC diagnostic pop")

/* Imports a native host function (one the base recomp runtime exposes, e.g.
 * recomp_printf) - NOT for calling real MIPS/ROM functions, those just need
 * a plain extern declaration resolved via the reference syms files. */
#define RECOMP_IMPORT(mod, func) \
    _Pragma("GCC diagnostic push") \
    _Pragma("GCC diagnostic ignored \"-Wunused-parameter\"") \
    _Pragma("GCC diagnostic ignored \"-Wreturn-type\"") \
    __attribute__((noinline, weak, used, section(".recomp_import." mod))) func {} \
    _Pragma("GCC diagnostic pop")

RECOMP_IMPORT("*", int recomp_printf(const char *fmt, ...));

#endif /* SPLITSCREEN_RECOMP_MACROS_H */
