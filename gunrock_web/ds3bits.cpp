#include <iostream>
#include <vector>
#include "LocalFileSystem.h"

using namespace std;

int main(int argc, char *argv[]) {
  if (argc != 2) {
    cerr << argv[0] << ": diskImageFile\n";
    return 1;
  }
  Disk disk(argv[1], UFS_BLOCK_SIZE);
  LocalFileSystem fs(&disk);
  super_t super;
  fs.readSuperBlock(&super);
  cout << "Super\n"
       << "inode_region_addr " << super.inode_region_addr << '\n'
       << "inode_region_len " << super.inode_region_len << '\n'
       << "num_inodes " << super.num_inodes << '\n'
       << "data_region_addr " << super.data_region_addr << '\n'
       << "data_region_len " << super.data_region_len << '\n'
       << "num_data " << super.num_data << "\n\n";
  vector<unsigned char> inodeBits(super.inode_bitmap_len * UFS_BLOCK_SIZE);
  vector<unsigned char> dataBits(super.data_bitmap_len * UFS_BLOCK_SIZE);
  fs.readInodeBitmap(&super, inodeBits.data());
  fs.readDataBitmap(&super, dataBits.data());
  cout << "Inode bitmap\n";
  for (int i = 0; i < (super.num_inodes + 7) / 8; ++i)
    cout << static_cast<unsigned int>(inodeBits[i]) << ' ';
  cout << "\n\nData bitmap\n";
  for (int i = 0; i < (super.num_data + 7) / 8; ++i)
    cout << static_cast<unsigned int>(dataBits[i]) << ' ';
  cout << '\n';
  return 0;
}
