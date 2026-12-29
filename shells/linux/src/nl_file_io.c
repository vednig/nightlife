#define _POSIX_C_SOURCE 200809L

#include "nl_file_io.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char *resolve_symlink_target(const char *path, GError **error) {
  char *cur = g_strdup(path);
  for (int hop = 0; hop < 32; hop++) {
    struct stat lst;
    if (lstat(cur, &lst) != 0) {
      if (errno == ENOENT) {
        /* Target does not exist yet; canonicalize parent directory */
        char *dir = g_path_get_dirname(cur);
        char *base = g_path_get_basename(cur);
        char *real_dir = realpath(dir, NULL);
        if (!real_dir) {
          g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                      "Cannot resolve target directory '%s': %s", dir, g_strerror(errno));
          g_free(dir);
          g_free(base);
          g_free(cur);
          return NULL;
        }
        char *res = g_build_filename(real_dir, base, NULL);
        free(real_dir);
        g_free(dir);
        g_free(base);
        g_free(cur);
        return res;
      }
      g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                  "Cannot stat '%s': %s", cur, g_strerror(errno));
      g_free(cur);
      return NULL;
    }

    if (!S_ISLNK(lst.st_mode)) {
      char *real = realpath(cur, NULL);
      if (real) {
        char *dup = g_strdup(real);
        free(real);
        g_free(cur);
        return dup;
      }
      return cur;
    }

    char linkbuf[PATH_MAX + 1];
    ssize_t n = readlink(cur, linkbuf, sizeof(linkbuf) - 1);
    if (n < 0) {
      g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                  "Cannot read symlink '%s': %s", cur, g_strerror(errno));
      g_free(cur);
      return NULL;
    }
    linkbuf[n] = '\0';

    char *next = NULL;
    if (g_path_is_absolute(linkbuf)) {
      next = g_strdup(linkbuf);
    } else {
      char *dir = g_path_get_dirname(cur);
      next = g_build_filename(dir, linkbuf, NULL);
      g_free(dir);
    }
    g_free(cur);
    cur = next;
  }

  g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_LOOP,
              "Too many levels of symbolic links for '%s'", path);
  g_free(cur);
  return NULL;
}

bool nl_atomic_write_file(const char *path, const uint8_t *bytes, size_t len, GError **error) {
  if (!path || !*path) {
    g_set_error(error, G_FILE_ERROR, G_FILE_ERROR_INVAL, "Empty destination path");
    return false;
  }

  char *target = resolve_symlink_target(path, error);
  if (!target) return false;

  mode_t mode = 0644;
  struct stat st;
  if (stat(target, &st) == 0) {
    mode = st.st_mode & 07777;
  } else if (errno != ENOENT) {
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                "Cannot stat '%s': %s", target, g_strerror(errno));
    g_free(target);
    return false;
  }

  char *dir = g_path_get_dirname(target);
  char *base = g_path_get_basename(target);
  char *tmpl = g_strdup_printf("%s/.%s.nlXXXXXX", dir, base);

  int fd = g_mkstemp(tmpl);
  if (fd < 0) {
    int errn = errno;
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errn),
                "Cannot create temp file in '%s': %s", dir, g_strerror(errn));
    g_free(tmpl);
    g_free(base);
    g_free(dir);
    g_free(target);
    return false;
  }

  size_t off = 0;
  while (off < len) {
    ssize_t w = write(fd, bytes + off, len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      int errn = errno;
      g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errn),
                  "Write failed for '%s': %s", tmpl, g_strerror(errn));
      close(fd);
      unlink(tmpl);
      g_free(tmpl);
      g_free(base);
      g_free(dir);
      g_free(target);
      return false;
    }
    off += (size_t)w;
  }

  if (fchmod(fd, mode) != 0) {
    int errn = errno;
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errn),
                "Cannot preserve permissions on '%s': %s", tmpl, g_strerror(errn));
    close(fd);
    unlink(tmpl);
    g_free(tmpl);
    g_free(base);
    g_free(dir);
    g_free(target);
    return false;
  }

  if (fsync(fd) != 0 && errno != EINVAL && errno != ENOTSUP) {
    int errn = errno;
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errn),
                "fsync failed on '%s': %s", tmpl, g_strerror(errn));
    close(fd);
    unlink(tmpl);
    g_free(tmpl);
    g_free(base);
    g_free(dir);
    g_free(target);
    return false;
  }

  if (close(fd) != 0) {
    int errn = errno;
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errn),
                "close failed on '%s': %s", tmpl, g_strerror(errn));
    unlink(tmpl);
    g_free(tmpl);
    g_free(base);
    g_free(dir);
    g_free(target);
    return false;
  }

  if (rename(tmpl, target) != 0) {
    int errn = errno;
    g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errn),
                "Atomic rename to '%s' failed: %s", target, g_strerror(errn));
    unlink(tmpl);
    g_free(tmpl);
    g_free(base);
    g_free(dir);
    g_free(target);
    return false;
  }

  int dfd = open(dir, O_RDONLY);
  if (dfd >= 0) {
    (void)fsync(dfd);
    close(dfd);
  }

  g_free(tmpl);
  g_free(base);
  g_free(dir);
  g_free(target);
  return true;
}
