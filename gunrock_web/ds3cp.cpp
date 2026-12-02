#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "LocalFileSystem.h"

using namespace std;

int main(int argc, char *argv[]) {
  if (argc == 4) {
    try {
      size_t end;
      int number = stoi(argv[3], &end);
      if (argv[3][end] == '\0') {
        ifstream source(argv[2], ios::binary);
        if (source) {
          // One extra byte detects files beyond the maximum supported size.
          vector<char> data(MAX_FILE_SIZE + 1);
          source.read(data.data(), data.size());
          if (!source.bad()) {
            Disk disk(argv[1], UFS_BLOCK_SIZE);
            LocalFileSystem fs(&disk);
            if (fs.write(number, data.data(), source.gcount()) >= 0) return 0;
          }
        }
      }
    } catch (const exception &) {}
  }
  cerr << "Could not write to dst_file\n";
  return 1;
}
