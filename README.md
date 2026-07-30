# Basic Filesystem

A persistent, FAT-based filesystem implemented in C and backed by a regular volume file. The project formats and mounts a virtual disk, manages block chains and directories, provides buffered file I/O, and includes an interactive shell for working with files inside the custom filesystem.

> This is an educational user-space filesystem. It operates through the included shell and API rather than mounting into the host operating system.

## Features

- Formats new volumes and remounts existing volumes
- Persists volume metadata, allocation state, directories, and file contents
- Uses a File Allocation Table (FAT) for free-space and file-chain management
- Resolves absolute and relative paths, including `.` and `..`
- Supports nested directories and current-working-directory state
- Provides buffered open, read, write, seek, and close operations
- Supports file creation, truncation, append mode, deletion, copying, and renaming
- Tracks file size and creation, modification, and access timestamps
- Includes an interactive shell and a raw-volume hexdump utility
- Supports x86-64 and AArch64 through supplied low-level LBA objects

## Quick start

### Prerequisites

- Linux or another compatible POSIX environment
- GCC
- GNU Make
- GNU Readline development files

On Ubuntu or Debian, install the build dependencies with:

```bash
sudo apt install build-essential libreadline-dev
```

### Build

```bash
git clone https://github.com/build4me2/Basic-Filesystem.git
cd Basic-Filesystem
make
```

### Run

Start the shell with a volume path, volume size in bytes, and logical block size:

```bash
./fsshell my-volume.img 10000000 512
```

On its first run, the program creates and formats the volume. Later runs with the same path and geometry mount the existing filesystem and preserve its contents.

The default Make target uses `SampleVolume`, a 10 MB volume, and 512-byte blocks:

```bash
make run
```

## Shell commands

| Command | Description | Example |
| --- | --- | --- |
| `ls` | List directory contents; supports `-a` and `-l` | `ls -l /docs` |
| `cd` | Change the current directory | `cd /docs` |
| `pwd` | Print the current filesystem path | `pwd` |
| `md` | Create a directory | `md projects` |
| `touch` | Create an empty file | `touch notes.txt` |
| `cat` | Print a file's contents | `cat notes.txt` |
| `cp` | Copy a file within the custom filesystem | `cp notes.txt backup.txt` |
| `mv` | Rename or move a file or directory | `mv notes.txt archive/notes.txt` |
| `rm` | Remove a file or empty directory | `rm backup.txt` |
| `cp2fs` | Copy a host file into the custom filesystem | `cp2fs ./photo.png photo.png` |
| `cp2l` | Copy a custom-filesystem file to the host | `cp2l photo.png ./restored.png` |
| `history` | Show shell command history | `history` |
| `help` | List available commands | `help` |
| `exit` | Flush filesystem state and close the shell | `exit` |

### Example session

```text
Prompt > md docs
Prompt > cd docs
Prompt > cp2fs /tmp/hello.txt hello.txt
Prompt > ls -l
-           32   hello.txt
Prompt > cat hello.txt
Hello from the host filesystem.
Prompt > cd /
Prompt > exit
System exiting
```

## How it works

```mermaid
flowchart LR
    A[fsshell commands] --> B[Directory and file APIs]
    B --> C[Path resolver]
    B --> D[Buffered I/O]
    C --> E[Directory entries]
    D --> F[FAT block chains]
    E --> F
    F --> G[LBA read and write layer]
    G --> H[Persistent volume file]
    I[Volume Control Block] --> F
    I --> E
```

### Volume lifecycle

1. The low-level partition layer opens or creates the host volume file.
2. Logical block `0` is checked for the filesystem signature and Volume Control Block (VCB).
3. A new volume initializes the VCB, FAT free chain, and root directory.
4. An existing volume loads its FAT, root directory, and working-directory state.
5. On exit, allocation metadata is flushed and in-memory state is released.

### On-disk organization

```text
Logical block 0       Volume Control Block
Following blocks      File Allocation Table
Allocated FAT chain   Root directory
Remaining chains      Subdirectories and file data
```

The VCB records the volume geometry, FAT location, root-directory location, free-chain head, and free-block count. Each FAT entry points to the next block in a chain or to an end-of-chain sentinel. The same table represents allocated file chains and the chain of currently free blocks.

Directories contain fixed-size entries with a name, byte size, starting block, timestamps, and file-type flags. Files and directories can occupy noncontiguous blocks because reads and writes follow their FAT chains.

## Filesystem API

### Buffered file I/O

Declared in [`b_io.h`](b_io.h):

```c
b_io_fd b_open(char *filename, int flags);
int b_read(b_io_fd fd, char *buffer, int count);
int b_write(b_io_fd fd, char *buffer, int count);
int b_seek(b_io_fd fd, off_t offset, int whence);
int b_close(b_io_fd fd);
```

`b_open` supports the standard access modes and the `O_CREAT`, `O_TRUNC`, and `O_APPEND` flags. Up to 20 files can be represented by the in-memory file-control-block table at one time.

### Directories and metadata

Declared in [`mfs.h`](mfs.h):

- `fs_mkdir`, `fs_rmdir`, and `fs_rename`
- `fs_opendir`, `fs_readdir`, and `fs_closedir`
- `fs_getcwd` and `fs_setcwd`
- `fs_isFile` and `fs_isDir`
- `fs_delete` and `fs_stat`

## Project structure

| Path | Responsibility |
| --- | --- |
| `fsInit.c` | Format, mount, and shutdown lifecycle |
| `fsVCB.[ch]` | Persistent Volume Control Block |
| `fsFreeSpace.[ch]` | FAT and free-block-chain management |
| `fsDirectory.[ch]` | Directory creation, loading, and persistence |
| `fsPath.[ch]` | Absolute and relative path resolution |
| `mfs.[ch]` | Directory, metadata, deletion, and rename API |
| `b_io.[ch]` | Buffered file operations and descriptor state |
| `fsshell.c` | Interactive filesystem shell |
| `fsLow.h`, `fsLow*.o` | Supplied logical-block access layer |
| `Hexdump/` | Standalone raw-volume inspection tool |

## Inspecting a volume

Build the included diagnostic utility:

```bash
cd Hexdump
make
```

Dump the first four 512-byte blocks of a volume:

```bash
./hexdump --file ../my-volume.img --start 0 --count 4
```

The utility displays hexadecimal bytes alongside printable ASCII, which is useful for examining persistent metadata and directory records.

## Development commands

```bash
make          # Build fsshell
make run      # Build and open the default SampleVolume
make clean    # Remove generated objects and fsshell
make vrun     # Run the default volume under Valgrind
```

To use a different volume with Make:

```bash
make run RUNOPTIONS="my-volume.img 10000000 512"
```

## Design notes

- The implementation is optimized for 512-byte logical blocks.
- Directory names are limited to 63 characters.
- Directories use a fixed 12-block allocation and do not grow dynamically.
- Empty files allocate their first data block only when content is written.
- File size and timestamps are written back to the parent directory when a file closes.
- The filesystem is designed for single-process shell use; global caches and descriptor state are not thread-safe.
- Metadata updates are persistent but not transactional, so the format does not provide crash recovery or journaling.
