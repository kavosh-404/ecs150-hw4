#include <iostream>
#include <string>
#include <vector>
#include "LocalFileSystem.h"

using namespace std;

int main(int argc, char *argv[]) {
  if (argc == 3) {
    try {
      size_t end;
      int number = stoi(argv[2], &end);
      if (argv[2][end] == '\0') {
        Disk disk(argv[1], UFS_BLOCK_SIZE);
        LocalFileSystem fs(&disk);
        inode_t inode;
        if (fs.stat(number, &inode) == 0 && inode.type == UFS_REGULAR_FILE) {
          vector<char> data(inode.size);
          if (fs.read(number, data.data(), inode.size) == inode.size) {
            cout << "File blocks\n";
            for (int i = 0; i < (inode.size + UFS_BLOCK_SIZE - 1) / UFS_BLOCK_SIZE; ++i)
              cout << inode.direct[i] << '\n';
            cout << "\nFile data\n";
            if (!data.empty()) cout.write(data.data(), data.size());
            return 0;
          }
        }
      }
    } catch (const exception &) {}
  }
  cerr << "Error reading file\n";
  return 1;
}
