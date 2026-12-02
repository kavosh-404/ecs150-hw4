# Project 4 implementation

Starter code: https://github.com/Davis-Systems/ecs150-projects, commit
`971d14e1492a00894aa54b8535dd6e623bf05b7a`.
See [README.md](README.md) for the original assignment. The HTTP component is
optional in that version of the assignment; this implementation includes it.

## Build and test

```sh
cd gunrock_web
make -j2
./test-readonly.sh
./test-readonly.sh -t 36
./test-readonly.sh -t 37
./test-readonly.sh -t 38
python3 regression/run.py
```

The default Makefile enables AddressSanitizer and treats compiler warnings as
errors. The regression runner also compiles its direct LocalFileSystem checks
with UndefinedBehaviorSanitizer. It uses temporary images, leaving the supplied
test fixtures unchanged. These checks were run locally on macOS; Linux CI is
not configured.

## Design

`LocalFileSystem.cpp` reads whole bitmap and inode regions as required. Allocation
uses the lowest free inode/block. A shared resize helper preserves existing
blocks, allocates growth, and frees the tail on shrink. Writes return a partial
byte count when data blocks run out. Create stages its allocation changes in
memory and only writes after it has enough space for both the child and the
parent directory. Unlink compacts directory entries and reclaims unused blocks.

The HTTP service implements PUT, GET, and DELETE under `/ds3/`. PUT creates
intermediate directories. Mutating requests use the provided Disk undo log;
exceptions, including a partial local write, roll back the entire request.
Directory GETs omit dot entries and return sorted names with `/` for directories.

The seven utilities follow the assignment's output formats and handle binary
file contents without relying on null termination.

## Regression coverage

- Invalid inodes, sizes, names, types, and protected dot entries.
- Repeated creates, block reuse, truncation, partial writes, inode exhaustion,
  and allocation reuse after deletion.
- Multi-block directories and block reclamation after compaction.
- Non-aligned inode table lengths and bitmaps spanning multiple disk blocks.
- Binary file copying and reading through the command-line utilities.
- HTTP creation, overwrite, listing, deletion, error codes, and persistence
  after restarting the server.
- Byte-for-byte disk comparison after failed HTTP requests, including failed
  intermediate-directory creation and overwriting a file on a full disk.

## Try the server

From `gunrock_web`:

```sh
./mkfs -f /tmp/project4.img -i 64 -d 64
./gunrock_web -i /tmp/project4.img -p 8080
```

In another terminal:

```sh
curl -X PUT --data-binary 'hello' http://localhost:8080/ds3/a/hello.txt
curl http://localhost:8080/ds3/a/
curl http://localhost:8080/ds3/a/hello.txt
curl -X DELETE http://localhost:8080/ds3/a/hello.txt
```

## Gradescope files

Submit these nine files from `gunrock_web`:

`LocalFileSystem.cpp`, `DistributedFileSystemService.cpp`, `ds3ls.cpp`,
`ds3cat.cpp`, `ds3bits.cpp`, `ds3mkdir.cpp`, `ds3touch.cpp`, `ds3cp.cpp`,
and `ds3rm.cpp`.

A local `submission.zip` containing only those files is included with the working
copy and excluded from Git. No Gradescope submission is performed by this project.
