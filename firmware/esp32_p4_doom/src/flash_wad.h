// An IWAD stored raw in the "wad" flash partition (written by upload_wad.sh), opened by the engine as a file.
#pragma once

#include <stddef.h>

// Mount point and file name: the engine opens FLASH_WAD_PATH with fopen() like any other WAD.
#define FLASH_WAD_MOUNT "/flash"
#define FLASH_WAD_PATH "/flash/iwad.wad"

// Finds the partition, checks the WAD header and directory, and registers the read-only VFS.
// Returns true when a valid WAD is there; *size (optional) = the WAD's length in bytes.
bool flash_wad_mount(size_t *size);
