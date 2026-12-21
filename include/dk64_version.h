#ifndef DK64_VERSION_H
#define DK64_VERSION_H

/* The splitscreen build's version - the one place to bump it for a release.
 *
 * Read by include/dk64_update_check.h (the update checker's current_version and the launcher's
 * "Splitscreen Co-op v..." label) and by icons/app.rc (the exe's Windows version resource), so
 * this header must stay plain preprocessor: rc.exe includes it too.
 *
 * Why the exe carries a version resource (2026-12-19): the 1.0.1 release exe, downloaded on a
 * second PC, was blocked by Microsoft Defender as "a virus or potentially unwanted software".
 * The same file scanned clean here with current signatures (MpCmdRun custom scan,
 * SHA-256 250915b9...), so the block came from Defender's cloud scoring of new downloads, which
 * weighs an unsigned exe with no product, company or version information as suspicious. The
 * release exe had none of them. A version resource removes one of those signals; only code
 * signing removes the "unknown publisher" one.
 *
 * DK64_SS_VERSION_STR is semver (a prerelease suffix like "-alpha" is allowed); the numeric
 * fields are its major.minor.patch for the resource's FILEVERSION. */
#define DK64_SS_VERSION_MAJOR 1
#define DK64_SS_VERSION_MINOR 1
#define DK64_SS_VERSION_PATCH 0
#define DK64_SS_VERSION_STR "1.1.0"

#endif
