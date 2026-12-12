#include "flash_wad.h"

#include <Arduino.h>
#include <errno.h>
#include <esp_partition.h>
#include <esp_vfs.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>

namespace {

const esp_partition_t *s_part = nullptr;
size_t s_size = 0;     // WAD length (from its own directory, not the partition size)
bool s_open = false;   // one open file at a time is all the engine needs
off_t s_pos = 0;

constexpr int kFd = 0;

uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool is_wad_name(const char *path) { return strcmp(path, "/iwad.wad") == 0; }

int vfs_open(const char *path, int flags, int mode) {
  (void)mode;
  if (!is_wad_name(path)) {
    errno = ENOENT;
    return -1;
  }
  if ((flags & O_ACCMODE) != O_RDONLY) {
    errno = EROFS;
    return -1;
  }
  if (s_open) {
    errno = EMFILE;
    return -1;
  }
  s_open = true;
  s_pos = 0;
  return kFd;
}

ssize_t vfs_read(int fd, void *dst, size_t len) {
  if (fd != kFd || !s_open) {
    errno = EBADF;
    return -1;
  }
  if ((size_t)s_pos >= s_size) {
    return 0;
  }
  if (len > s_size - (size_t)s_pos) {
    len = s_size - (size_t)s_pos;
  }
  if (esp_partition_read(s_part, (size_t)s_pos, dst, len) != ESP_OK) {
    errno = EIO;
    return -1;
  }
  s_pos += (off_t)len;
  return (ssize_t)len;
}

off_t vfs_lseek(int fd, off_t off, int whence) {
  if (fd != kFd || !s_open) {
    errno = EBADF;
    return -1;
  }
  off_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? s_pos : (off_t)s_size;
  off_t pos = base + off;
  if (pos < 0) {
    errno = EINVAL;
    return -1;
  }
  s_pos = pos;
  return pos;
}

int vfs_close(int fd) {
  if (fd != kFd || !s_open) {
    errno = EBADF;
    return -1;
  }
  s_open = false;
  return 0;
}

void fill_stat(struct stat *st) {
  memset(st, 0, sizeof(*st));
  st->st_mode = S_IFREG | 0444;
  st->st_size = (off_t)s_size;
}

int vfs_fstat(int fd, struct stat *st) {
  if (fd != kFd || !s_open) {
    errno = EBADF;
    return -1;
  }
  fill_stat(st);
  return 0;
}

int vfs_stat(const char *path, struct stat *st) {
  if (!is_wad_name(path)) {
    errno = ENOENT;
    return -1;
  }
  fill_stat(st);
  return 0;
}

// Reads the WAD header and directory; returns the length the directory says the file has, or 0 if not a WAD.
size_t wad_length(const esp_partition_t *p) {
  uint8_t hdr[12];
  if (esp_partition_read(p, 0, hdr, sizeof(hdr)) != ESP_OK) {
    return 0;
  }
  if (memcmp(hdr + 1, "WAD", 3) != 0 || (hdr[0] != 'I' && hdr[0] != 'P')) {
    return 0;
  }
  const uint32_t numlumps = le32(hdr + 4);
  const uint32_t dirofs = le32(hdr + 8);
  const uint64_t dirend = (uint64_t)dirofs + (uint64_t)numlumps * 16u;
  if (numlumps == 0 || dirend > p->size) {
    return 0;
  }
  uint64_t end = dirend;
  uint8_t ent[16 * 32];
  for (uint32_t i = 0; i < numlumps;) {
    const uint32_t n = numlumps - i < 32 ? numlumps - i : 32;
    if (esp_partition_read(p, dirofs + i * 16u, ent, n * 16u) != ESP_OK) {
      return 0;
    }
    for (uint32_t k = 0; k < n; k++) {
      const uint64_t e = (uint64_t)le32(ent + 16 * k) + le32(ent + 16 * k + 4);
      if (e > end) end = e;
    }
    i += n;
  }
  return end <= p->size ? (size_t)end : 0;
}

}  // namespace

bool flash_wad_mount(size_t *size) {
  s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "wad");
  if (!s_part) {
    Serial.println("[doom] no \"wad\" partition in this build's partition table");
    return false;
  }
  s_size = wad_length(s_part);
  if (s_size == 0) {
    Serial.printf("[doom] flash partition \"wad\" (%u KB at 0x%06x) holds no WAD; see upload_wad.sh\n",
                  (unsigned)(s_part->size / 1024), (unsigned)s_part->address);
    return false;
  }

  esp_vfs_t vfs = {};
  vfs.flags = ESP_VFS_FLAG_DEFAULT;
  vfs.open = &vfs_open;
  vfs.read = &vfs_read;
  vfs.lseek = &vfs_lseek;
  vfs.close = &vfs_close;
  vfs.fstat = &vfs_fstat;
  vfs.stat = &vfs_stat;
  if (esp_vfs_register(FLASH_WAD_MOUNT, &vfs, nullptr) != ESP_OK) {
    Serial.println("[doom] esp_vfs_register(" FLASH_WAD_MOUNT ") failed");
    return false;
  }
  if (size) {
    *size = s_size;
  }
  return true;
}
