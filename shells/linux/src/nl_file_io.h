#ifndef NL_FILE_IO_H
#define NL_FILE_IO_H

#include <glib.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Atomic file write that resolves symlinks to their target, preserves the
 * existing file's POSIX permissions (or 0644 on new files), creates a temp
 * file in the target directory (never unlinking destination on temp failure),
 * fsyncs, and atomically renames over the target.
 */
bool nl_atomic_write_file(const char *path, const uint8_t *bytes, size_t len, GError **error);

#endif /* NL_FILE_IO_H */
