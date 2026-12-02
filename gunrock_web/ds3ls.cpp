#include <algorithm>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "LocalFileSystem.h"

using namespace std;

bool compareByName(const dir_ent_t &a, const dir_ent_t &b) {
  return strcmp(a.name, b.name) < 0;
}

int main(int argc, char *argv[]) {
  if (argc == 3) {
    Disk disk(argv[1], UFS_BLOCK_SIZE);
    LocalFileSystem fs(&disk);
    int number = UFS_ROOT_DIRECTORY_INODE_NUMBER;
    stringstream path(argv[2]);
    string component, name = "/";
    while (getline(path, component, '/')) {
      if (component.empty()) continue;
      number = fs.lookup(number, component);
      if (number < 0) break;
      name = component;
    }
    inode_t inode;
    if (number >= 0 && fs.stat(number, &inode) == 0) {
      if (inode.type == UFS_REGULAR_FILE) {
        cout << number << '\t' << name << '\n';
        return 0;
      }
      vector<dir_ent_t> directory(inode.size / sizeof(dir_ent_t));
      if (fs.read(number, directory.data(), inode.size) == inode.size) {
        sort(directory.begin(), directory.end(), compareByName);
        for (size_t i = 0; i < directory.size(); ++i)
          if (directory[i].inum >= 0)
            cout << directory[i].inum << '\t' << directory[i].name << '\n';
        return 0;
      }
    }
  }
  cerr << "Directory not found\n";
  return 1;
}
