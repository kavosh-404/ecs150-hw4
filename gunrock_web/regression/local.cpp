#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>
#include "LocalFileSystem.h"

int main(int argc, char **argv) {
  assert(argc == 2);
  Disk disk(argv[1], UFS_BLOCK_SIZE);
  LocalFileSystem fs(&disk);
  inode_t inode, before;
  super_t super;
  fs.readSuperBlock(&super);
  assert(fs.stat(-1, &inode) == -EINVALIDINODE);
  assert(fs.stat(super.num_inodes, &inode) == -EINVALIDINODE);
  assert(fs.stat(1, &inode) == -EINVALIDINODE);
  assert(fs.create(0, UFS_REGULAR_FILE, "") == -EINVALIDNAME);
  assert(fs.create(0, UFS_REGULAR_FILE, std::string(28, 'x')) == -EINVALIDNAME);
  assert(fs.create(0, UFS_REGULAR_FILE, "a/b") == -EINVALIDNAME);
  assert(fs.create(0, 10, "bad") == -EINVALIDTYPE);
  assert(fs.unlink(0, ".") == -EUNLINKNOTALLOWED);
  assert(fs.unlink(0, "..") == -EUNLINKNOTALLOWED);
  assert(fs.unlink(0, "absent") == 0);
  int file = fs.create(0, UFS_REGULAR_FILE, "file");
  assert(file == 1);
  assert(fs.create(0, UFS_REGULAR_FILE, "file") == file);
  assert(fs.create(0, UFS_DIRECTORY, "file") == -EINVALIDTYPE);
  assert(fs.create(file, UFS_REGULAR_FILE, "child") == -EINVALIDINODE);
  assert(fs.write(0, "x", 1) == -EINVALIDTYPE);
  assert(fs.write(file, "", -1) == -EINVALIDSIZE);
  assert(fs.write(file, "", MAX_FILE_SIZE + 1) == -EINVALIDSIZE);
  assert(fs.read(file, &inode, -1) == -EINVALIDSIZE);
  std::vector<char> data(MAX_FILE_SIZE), output(MAX_FILE_SIZE + 1);
  for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<char>(i % 251);
  assert(fs.write(file, data.data(), 8193) == 8193);
  fs.stat(file, &before);
  assert(before.direct[0] == static_cast<unsigned>(super.data_region_addr + 1));
  assert(fs.read(file, output.data(), output.size()) == 8193);
  assert(memcmp(data.data(), output.data(), 8193) == 0);
  assert(fs.read(file, output.data(), 17) == 17);
  assert(fs.write(file, data.data(), 4097) == 4097);
  fs.stat(file, &inode);
  assert(inode.direct[0] == before.direct[0] && inode.direct[1] == before.direct[1]);
  int other = fs.create(0, UFS_REGULAR_FILE, "other");
  assert(other == 2);
  assert(fs.write(other, "x", 1) == 1);
  fs.stat(other, &inode);
  assert(inode.direct[0] == before.direct[2]);
  assert(fs.unlink(0, "other") == 0);
  assert(fs.write(file, data.data(), MAX_FILE_SIZE) == MAX_FILE_SIZE);
  other = fs.create(0, UFS_REGULAR_FILE, "other");
  assert(fs.write(other, data.data(), 8192) == 4096);
  assert(fs.create(0, UFS_DIRECTORY, "full") == -ENOTENOUGHSPACE);
  assert(fs.lookup(0, "full") == -ENOTFOUND);
  assert(fs.write(other, "", 0) == 0);
  assert(fs.write(file, "", 0) == 0);
  int dir = fs.create(0, UFS_DIRECTORY, "dir");
  assert(dir == 3);
  assert(fs.lookup(dir, ".") == dir && fs.lookup(dir, "..") == 0);
  int child = fs.create(dir, UFS_REGULAR_FILE, "child");
  assert(child == 4);
  assert(fs.unlink(0, "dir") == -EDIRNOTEMPTY);
  assert(fs.unlink(dir, "child") == 0);
  assert(fs.unlink(0, "dir") == 0);
  assert(fs.unlink(0, "file") == 0);
  assert(fs.unlink(0, "other") == 0);
  // Cross a directory block boundary, then compact and reclaim the last block.
  for (int i = 0; i < 130; ++i)
    assert(fs.create(0, UFS_REGULAR_FILE, "f" + std::to_string(i)) == i + 1);
  fs.stat(0, &before);
  assert(before.size == 132 * static_cast<int>(sizeof(dir_ent_t)));
  for (int i = 0; i < 130; ++i) assert(fs.unlink(0, "f" + std::to_string(i)) == 0);
  fs.stat(0, &inode);
  assert(inode.size == 64 && inode.direct[0] == before.direct[0]);
  std::vector<unsigned char> bits(super.data_bitmap_len * UFS_BLOCK_SIZE);
  fs.readDataBitmap(&super, bits.data());
  assert(bits[0] == 1);
  for (size_t i = 1; i < bits.size(); ++i) assert(bits[i] == 0);
  // Exhaust inodes with empty files: failure cannot consume another data block.
  for (int i = 1; i < super.num_inodes; ++i)
    assert(fs.create(0, UFS_REGULAR_FILE, "n" + std::to_string(i)) == i);
  assert(fs.create(0, UFS_REGULAR_FILE, "overflow") == -ENOTENOUGHSPACE);
  assert(fs.unlink(0, "n1") == 0);
  assert(fs.create(0, UFS_REGULAR_FILE, "reused") == 1);
  std::cout << "Local filesystem regression checks passed\n";
}
