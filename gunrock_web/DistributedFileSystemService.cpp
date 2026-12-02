#include <algorithm>
#include <string>
#include <vector>

#include "DistributedFileSystemService.h"
#include "ClientError.h"
#include "ufs.h"

using namespace std;

namespace {
vector<string> pathParts(HTTPRequest *request) {
  vector<string> raw = request->getPathComponents();
  vector<string> result;
  for (size_t i = 0; i < raw.size(); ++i)
    if (!raw[i].empty()) result.push_back(raw[i]);
  if (result.empty() || result[0] != "ds3") throw ClientError::badRequest();
  result.erase(result.begin());
  for (size_t i = 0; i < result.size(); ++i)
    if (result[i].size() >= DIR_ENT_NAME_SIZE || result[i] == "." ||
        result[i] == ".." || result[i].find('\0') != string::npos)
      throw ClientError::badRequest();
  return result;
}

int checked(int result) {
  if (result >= 0) return result;
  if (result == -ENOTFOUND) throw ClientError::notFound();
  if (result == -ENOTENOUGHSPACE) throw ClientError::insufficientStorage();
  throw ClientError::badRequest();
}

int resolve(LocalFileSystem *fs, const vector<string> &parts, size_t count) {
  int number = UFS_ROOT_DIRECTORY_INODE_NUMBER;
  for (size_t i = 0; i < count; ++i) number = checked(fs->lookup(number, parts[i]));
  return number;
}

// Roll back every mutation if an exception leaves the handler.
class Transaction {
 public:
  explicit Transaction(Disk *disk) : disk(disk), done(false) { disk->beginTransaction(); }
  ~Transaction() { if (!done) disk->rollback(); }
  void commit() { disk->commit(); done = true; }
 private:
  Disk *disk;
  bool done;
};
}

DistributedFileSystemService::DistributedFileSystemService(string diskFile)
    : HttpService("/ds3/") {
  fileSystem = new LocalFileSystem(new Disk(diskFile, UFS_BLOCK_SIZE));
}

void DistributedFileSystemService::get(HTTPRequest *request, HTTPResponse *response) {
  vector<string> parts = pathParts(request);
  int number = resolve(fileSystem, parts, parts.size());
  inode_t inode;
  checked(fileSystem->stat(number, &inode));
  if (inode.type == UFS_REGULAR_FILE) {
    vector<char> data(inode.size);
    checked(fileSystem->read(number, data.data(), inode.size));
    response->setBody(data.empty() ? string() : string(data.data(), data.size()));
    return;
  }
  vector<dir_ent_t> directory(inode.size / sizeof(dir_ent_t));
  checked(fileSystem->read(number, directory.data(), inode.size));
  vector<string> names;
  for (size_t i = 0; i < directory.size(); ++i) {
    string name(directory[i].name);
    if (directory[i].inum < 0 || name == "." || name == "..") continue;
    inode_t child;
    checked(fileSystem->stat(directory[i].inum, &child));
    if (child.type == UFS_DIRECTORY) name += '/';
    names.push_back(name);
  }
  sort(names.begin(), names.end());
  string body;
  for (size_t i = 0; i < names.size(); ++i) body += names[i] + '\n';
  response->setBody(body);
}

void DistributedFileSystemService::put(HTTPRequest *request, HTTPResponse *response) {
  vector<string> parts = pathParts(request);
  if (parts.empty() || request->getPath().back() == '/') throw ClientError::badRequest();
  string body = request->getBody();
  if (body.size() > MAX_FILE_SIZE) throw ClientError::badRequest();
  Transaction transaction(fileSystem->disk);
  int parent = UFS_ROOT_DIRECTORY_INODE_NUMBER;
  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    int number = fileSystem->lookup(parent, parts[i]);
    if (number == -ENOTFOUND) number = fileSystem->create(parent, UFS_DIRECTORY, parts[i]);
    checked(number);
    inode_t inode;
    checked(fileSystem->stat(number, &inode));
    if (inode.type != UFS_DIRECTORY) throw ClientError::conflict();
    parent = number;
  }
  int number = checked(fileSystem->create(parent, UFS_REGULAR_FILE, parts.back()));
  int written = checked(fileSystem->write(number, body.data(), body.size()));
  if (static_cast<size_t>(written) != body.size()) throw ClientError::insufficientStorage();
  response->setBody("");
  transaction.commit();
}

void DistributedFileSystemService::del(HTTPRequest *request, HTTPResponse *response) {
  vector<string> parts = pathParts(request);
  if (parts.empty()) throw ClientError::badRequest();
  int parent = resolve(fileSystem, parts, parts.size() - 1);
  checked(fileSystem->lookup(parent, parts.back()));
  Transaction transaction(fileSystem->disk);
  checked(fileSystem->unlink(parent, parts.back()));
  response->setBody("");
  transaction.commit();
}
