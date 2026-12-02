#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "LocalFileSystem.h"
#include "ufs.h"

using namespace std;

namespace {
int blocks(int size) { return (size + UFS_BLOCK_SIZE - 1) / UFS_BLOCK_SIZE; }

bool allocated(const vector<unsigned char> &bitmap, int index) {
  return (bitmap[index / 8] & (1u << (index % 8))) != 0;
}

void mark(vector<unsigned char> &bitmap, int index, bool used) {
  if (used) bitmap[index / 8] |= 1u << (index % 8);
  else bitmap[index / 8] &= ~(1u << (index % 8));
}

int allocate(vector<unsigned char> &bitmap, int count) {
  for (int i = 0; i < count; ++i) {
    if (!allocated(bitmap, i)) {
      mark(bitmap, i, true);
      return i;
    }
  }
  return -1;
}

bool validName(const string &name) {
  return !name.empty() && name.size() < DIR_ENT_NAME_SIZE &&
         name.find('/') == string::npos && name.find('\0') == string::npos;
}

// Stage allocation changes in memory. Failed creates never reach the disk.
struct Metadata {
  LocalFileSystem &fs;
  super_t super;
  vector<unsigned char> inodeBits, dataBits;
  vector<inode_t> inodes;

  explicit Metadata(LocalFileSystem &fs) : fs(fs) {
    fs.readSuperBlock(&super);
    inodeBits.resize(super.inode_bitmap_len * UFS_BLOCK_SIZE);
    dataBits.resize(super.data_bitmap_len * UFS_BLOCK_SIZE);
    inodes.resize(super.num_inodes);
    fs.readInodeBitmap(&super, inodeBits.data());
    fs.readDataBitmap(&super, dataBits.data());
    fs.readInodeRegion(&super, inodes.data());
  }

  bool valid(int number) const {
    return number >= 0 && number < super.num_inodes && allocated(inodeBits, number);
  }

  void save() {
    fs.writeInodeRegion(&super, inodes.data());
    fs.writeInodeBitmap(&super, inodeBits.data());
    fs.writeDataBitmap(&super, dataBits.data());
  }

  // Keep the old prefix of blocks; allocate the lowest free blocks for growth.
  // Return the capacity obtained, which can be shorter than requested.
  int resize(inode_t &inode, int size) {
    int oldCount = blocks(inode.size);
    int newCount = blocks(size);
    for (int i = newCount; i < oldCount; ++i) {
      mark(dataBits, inode.direct[i] - super.data_region_addr, false);
      inode.direct[i] = 0;
    }
    for (int i = oldCount; i < newCount; ++i) {
      int index = allocate(dataBits, super.num_data);
      if (index < 0) {
        size = i * UFS_BLOCK_SIZE;
        break;
      }
      inode.direct[i] = super.data_region_addr + index;
    }
    inode.size = size;
    return size;
  }

  void store(const inode_t &inode, const void *data) {
    const char *bytes = static_cast<const char *>(data);
    for (int i = 0; i < blocks(inode.size); ++i) {
      char block[UFS_BLOCK_SIZE] = {};
      int offset = i * UFS_BLOCK_SIZE;
      memcpy(block, bytes + offset, min(UFS_BLOCK_SIZE, inode.size - offset));
      fs.disk->writeBlock(inode.direct[i], block);
    }
  }
};

vector<dir_ent_t> entries(LocalFileSystem &fs, int number, const inode_t &inode) {
  vector<dir_ent_t> result(inode.size / sizeof(dir_ent_t));
  fs.read(number, result.data(), inode.size);
  return result;
}
} // namespace

LocalFileSystem::LocalFileSystem(Disk *disk) : disk(disk) {}

void LocalFileSystem::readSuperBlock(super_t *super) {
  char block[UFS_BLOCK_SIZE];
  disk->readBlock(0, block);
  memcpy(super, block, sizeof(*super));
}

void LocalFileSystem::readInodeBitmap(super_t *super, unsigned char *bitmap) {
  for (int i = 0; i < super->inode_bitmap_len; ++i)
    disk->readBlock(super->inode_bitmap_addr + i, bitmap + i * UFS_BLOCK_SIZE);
}

void LocalFileSystem::writeInodeBitmap(super_t *super, unsigned char *bitmap) {
  for (int i = 0; i < super->inode_bitmap_len; ++i)
    disk->writeBlock(super->inode_bitmap_addr + i, bitmap + i * UFS_BLOCK_SIZE);
}

void LocalFileSystem::readDataBitmap(super_t *super, unsigned char *bitmap) {
  for (int i = 0; i < super->data_bitmap_len; ++i)
    disk->readBlock(super->data_bitmap_addr + i, bitmap + i * UFS_BLOCK_SIZE);
}

void LocalFileSystem::writeDataBitmap(super_t *super, unsigned char *bitmap) {
  for (int i = 0; i < super->data_bitmap_len; ++i)
    disk->writeBlock(super->data_bitmap_addr + i, bitmap + i * UFS_BLOCK_SIZE);
}

void LocalFileSystem::readInodeRegion(super_t *super, inode_t *inodes) {
  vector<char> region(super->inode_region_len * UFS_BLOCK_SIZE);
  for (int i = 0; i < super->inode_region_len; ++i)
    disk->readBlock(super->inode_region_addr + i, region.data() + i * UFS_BLOCK_SIZE);
  memcpy(inodes, region.data(), super->num_inodes * sizeof(inode_t));
}

void LocalFileSystem::writeInodeRegion(super_t *super, inode_t *inodes) {
  // Preserve padding in the last block if num_inodes is not block aligned.
  vector<char> region(super->inode_region_len * UFS_BLOCK_SIZE);
  for (int i = 0; i < super->inode_region_len; ++i)
    disk->readBlock(super->inode_region_addr + i, region.data() + i * UFS_BLOCK_SIZE);
  memcpy(region.data(), inodes, super->num_inodes * sizeof(inode_t));
  for (int i = 0; i < super->inode_region_len; ++i)
    disk->writeBlock(super->inode_region_addr + i, region.data() + i * UFS_BLOCK_SIZE);
}

int LocalFileSystem::stat(int number, inode_t *inode) {
  super_t super;
  readSuperBlock(&super);
  if (number < 0 || number >= super.num_inodes) return -EINVALIDINODE;
  vector<unsigned char> bitmap(super.inode_bitmap_len * UFS_BLOCK_SIZE);
  readInodeBitmap(&super, bitmap.data());
  if (!allocated(bitmap, number)) return -EINVALIDINODE;
  vector<inode_t> inodes(super.num_inodes);
  readInodeRegion(&super, inodes.data());
  *inode = inodes[number];
  return 0;
}

int LocalFileSystem::read(int number, void *buffer, int size) {
  if (size < 0) return -EINVALIDSIZE;
  inode_t inode;
  if (stat(number, &inode) < 0) return -EINVALIDINODE;
  size = min(size, inode.size);
  char *bytes = static_cast<char *>(buffer);
  for (int offset = 0; offset < size; offset += UFS_BLOCK_SIZE) {
    char block[UFS_BLOCK_SIZE];
    disk->readBlock(inode.direct[offset / UFS_BLOCK_SIZE], block);
    memcpy(bytes + offset, block, min(UFS_BLOCK_SIZE, size - offset));
  }
  return size;
}

int LocalFileSystem::lookup(int parent, string name) {
  inode_t inode;
  if (stat(parent, &inode) < 0 || inode.type != UFS_DIRECTORY) return -EINVALIDINODE;
  vector<dir_ent_t> directory = entries(*this, parent, inode);
  for (size_t i = 0; i < directory.size(); ++i)
    if (directory[i].inum >= 0 && name == directory[i].name) return directory[i].inum;
  return -ENOTFOUND;
}

int LocalFileSystem::create(int parent, int type, string name) {
  if (!validName(name)) return -EINVALIDNAME;
  if (type != UFS_DIRECTORY && type != UFS_REGULAR_FILE) return -EINVALIDTYPE;
  Metadata metadata(*this);
  if (!metadata.valid(parent) || metadata.inodes[parent].type != UFS_DIRECTORY)
    return -EINVALIDINODE;
  inode_t &parentInode = metadata.inodes[parent];
  vector<dir_ent_t> directory = entries(*this, parent, parentInode);
  for (size_t i = 0; i < directory.size(); ++i) {
    if (directory[i].inum >= 0 && name == directory[i].name) {
      int number = directory[i].inum;
      return metadata.inodes[number].type == type ? number : -EINVALIDTYPE;
    }
  }
  int number = allocate(metadata.inodeBits, metadata.super.num_inodes);
  if (number < 0) return -ENOTENOUGHSPACE;
  inode_t &child = metadata.inodes[number];
  memset(&child, 0, sizeof(child));
  child.type = type;
  dir_ent_t initial[2] = {};
  if (type == UFS_DIRECTORY) {
    if (metadata.resize(child, sizeof(initial)) != sizeof(initial)) return -ENOTENOUGHSPACE;
    strcpy(initial[0].name, ".");
    initial[0].inum = number;
    strcpy(initial[1].name, "..");
    initial[1].inum = parent;
  }
  dir_ent_t entry = {};
  memcpy(entry.name, name.c_str(), name.size() + 1);
  entry.inum = number;
  directory.push_back(entry);
  int size = directory.size() * sizeof(dir_ent_t);
  if (size > MAX_FILE_SIZE || metadata.resize(parentInode, size) != size)
    return -ENOTENOUGHSPACE;
  if (type == UFS_DIRECTORY) metadata.store(child, initial);
  metadata.store(parentInode, directory.data());
  metadata.save();
  return number;
}

int LocalFileSystem::write(int number, const void *buffer, int size) {
  if (size < 0 || size > MAX_FILE_SIZE) return -EINVALIDSIZE;
  Metadata metadata(*this);
  if (!metadata.valid(number)) return -EINVALIDINODE;
  inode_t &inode = metadata.inodes[number];
  if (inode.type != UFS_REGULAR_FILE) return -EINVALIDTYPE;
  int written = metadata.resize(inode, size);
  metadata.store(inode, buffer);
  metadata.save();
  return written;
}

int LocalFileSystem::unlink(int parent, string name) {
  if (name == "." || name == "..") return -EUNLINKNOTALLOWED;
  if (!validName(name)) return -EINVALIDNAME;
  Metadata metadata(*this);
  if (!metadata.valid(parent) || metadata.inodes[parent].type != UFS_DIRECTORY)
    return -EINVALIDINODE;
  inode_t &parentInode = metadata.inodes[parent];
  vector<dir_ent_t> directory = entries(*this, parent, parentInode);
  size_t index = 0;
  while (index < directory.size() &&
         (directory[index].inum < 0 || name != directory[index].name)) ++index;
  if (index == directory.size()) return 0;
  int number = directory[index].inum;
  inode_t &child = metadata.inodes[number];
  if (child.type == UFS_DIRECTORY) {
    vector<dir_ent_t> children = entries(*this, number, child);
    for (size_t i = 0; i < children.size(); ++i)
      if (children[i].inum >= 0 && strcmp(children[i].name, ".") != 0 &&
          strcmp(children[i].name, "..") != 0) return -EDIRNOTEMPTY;
  }
  metadata.resize(child, 0);
  memset(&child, 0, sizeof(child));
  mark(metadata.inodeBits, number, false);
  directory.erase(directory.begin() + index);
  metadata.resize(parentInode, directory.size() * sizeof(dir_ent_t));
  metadata.store(parentInode, directory.data());
  metadata.save();
  return 0;
}
