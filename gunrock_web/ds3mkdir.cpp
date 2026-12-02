#include <iostream>
#include <string>
#include "LocalFileSystem.h"

int main(int argc, char *argv[]) {
  if (argc == 4) {
    try {
      size_t end;
      int parent = std::stoi(argv[2], &end);
      if (argv[2][end] == '\0') {
        Disk disk(argv[1], UFS_BLOCK_SIZE);
        LocalFileSystem fs(&disk);
        if (fs.create(parent, UFS_DIRECTORY, argv[3]) >= 0) return 0;
      }
    } catch (const std::exception &) {}
  }
  std::cerr << "Error creating directory\n";
  return 1;
}
