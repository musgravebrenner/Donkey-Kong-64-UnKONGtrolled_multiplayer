/* IMPORTANT: do NOT add explicit output-section rules for .recomp_patch,
 * .recomp_export, .recomp_event, .recomp_hook.*, .recomp_hook_return.*,
 * .recomp_callback.*, or .recomp_import.* here. RecompModTool identifies
 * which function a hook/callback/import section refers to by its exact
 * input section name (e.g. ".recomp_hook.func_global_asm_805FE7FC" or
 * ".recomp_callback.*:recomp_on_file_start") - collecting them into a
 * single generically-named output section (as an earlier version of this
 * script did) silently strips that suffix and the hook/callback is never
 * registered, with no error at build or load time. Let the linker's
 * default behavior keep each input section as its own same-named output
 * section instead. */

RAMBASE = 0x81000000;

MEMORY {
    extram(ARWX) : ORIGIN = RAMBASE, LENGTH = 64M
}

SECTIONS {
    /DISCARD/ : { *(.got) *(.MIPS.abiflags) *(.reginfo) *(.pdr) *(.comment) }
}
