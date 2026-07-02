# LZXa

This is LZXa an open source LZX archiver — a clean-room reimplementation of Jonathan Forbes and Tomi Poutanen's LZX 1.21, with a portable C library and a command-line tool compatible with the original `LZX` syntax.

## [amigazen project](http://www.amigazen.com)

*A web, suddenly*

*Forty years meditation*

*Minds awaken, free*

**amigazen project** uses modern software development tools and methods to update and rerelease classic Amiga open source software. Projects include a new AWeb, ToolManager, Amiga Python 2, **LZXa**, and the ToolKit project – a universal SDK for Amiga.

Key to the amigazen project approach is ensuring every project can be built with the same common set of development tools and configurations, so the ToolKit project was created to provide a standard configuration for Amiga development. All *amigazen project* releases are guaranteed to build against the ToolKit standard so that anyone can download and begin contributing straightaway without having to tailor the toolchain for their own setup.

Jonathan Forbes and Tomi Poutanen (authors of the original LZX) are not affiliated with the amigazen project. LZX 1.21 was published by Data Compression Technologies in 1995; this tree is an independent reimplementation written from format documentation and reference behaviour, not a derivative of the original LZX sources.

The amigazen project philosophy is based on openness:

*Open* to anyone and everyone – *Open* source and free for all – *Open* your mind and create!

PRs for all projects are gratefully received at [GitHub](https://github.com/amigazen/). While the focus now is on classic 68k software, it is intended that all amigazen project releases can be ported to other Amiga-like systems including AROS and MorphOS where feasible.

LZXa is distributed under the [BSD 2-Clause License](LICENSE.md).

## About LZXa

LZX was a high-performance Amiga archiver introduced in 1995, using an LZ77 and Huffman codec that outperformed contemporary PC and Amiga tools on both compression ratio and speed. Archives use the `.lzx` extension and a self-describing entry layout with per-file and per-header CRC32 checks.

**LZXa** (`alzx` library + `lzx` CLI) recreates that format in pure **ANSI C (C89)** targeting especially vbcc on 68k AmigaOS but compatible with any recent C compiler on any platform. The command line options follow the original LZX 1.21 command line : `a` adds files, `c` concatenates archives, `e` / `x` extract (with or without paths), and so on. The library (`libalzx.a`) exposes read/write APIs for embedding LZX support in other programs.

Merged file groups — where several directory entries share one compressed bitstream — are decoded as a single LZX payload and split by each entry's `original_size`, matching original LZX behaviour.

## Features

- **LZX 1.21–compatible CLI** — same commands, options, and usage line as the original archiver (`lzx -<options> <command> <archive> …`).
- **Debug output** - additional 'secret' -D option provides verbose output for debugging purposes
- **Compress and decompress** — levels `-1` (fast), `-2` (default), `-3` / `-9` (maximum); `-0` store uncompressed.
- **Archive operations** — add, fast add (`af`), update, freshen, replace, delete, concatenate, list (`l` / `v`), test, print, extract.
- **Merged groups** — read path collects merged entries, decodes one stream, and verifies each slice CRC.
- **Integrity** — header and data CRC32 (zlib polynomial); extract and test report `BAD CRC` but continue through the archive.
- **Progress output** — LZX-style console progress (including `\r` byte counts) on extract and test.
- **Library** — `libalzx.a` / `alzx.h` for integration; host smoke-test build (`make HOST=1`) for development on macOS/Linux.

## Requirements

- **OS:** AmigaOS 2.04 or later (as for original LZX). Built and tested on classic Amiga with NDK 3.2.
- **CPU:** Default 68000 build target selected via vbcc `+aos68k_posix` config when building for Amiga with vbcc.
- **Memory:** Similar to original LZX — roughly 500K while archiving (including executable and stack) and ~175K while extracting; exact use depends on merge group sizes and compression level.
- **Storage:** Original LZX documents a 2 GB maximum archive size and 255-character path names; LZXa observes the same format limits.

## Building

Sources live under `Source/`. LZXa is built with **vbcc** and **GNU make** on Amiga:

```text
cd Source
make
```

This produces `lzx` (CLI) and `libalzx.a` (library).

## Commands

Enter `lzx` with no arguments to print the built-in help (from `cli.txt`). Summary:

| Cmd | Action |
|-----|--------|
| `a` | Add file(s) to archive |
| `af` | Add file(s), faster |
| `c` | Concatenate archive(s) into one |
| `d` | Delete file(s) from archive |
| `e` | Extract file(s) (names only) |
| `f` | Freshen file(s) in archive |
| `l` | List file(s), terse |
| `p` | Print file(s) to stdout |
| `r` | Replace file(s) in archive |
| `t` | Test file(s) in archive |
| `u` | Update file(s) in archive |
| `v` / `vn` | List file(s), verbose |
| `x` | Extract with full path |

Common options include `-x` (preserve paths when adding), `-r` (recurse), `-p` (pause), `-M` (merge group size limit), `-0` … `-9` (store / compression levels), `-D` (CRC debug on stderr), and `--` (stop option parsing). 

### Examples

```text
lzx a backup.lzx Work:Sources/#?
lzx -x -r a project.lzx Work:MyProject
lzx v project.lzx
lzx x project.lzx RAM:Out
lzx t backup.lzx
lzx c all.lzx part1.lzx part2.lzx
```

Use `a` to create or append to an archive; do not use `c` for that (`c` is concatenate only).

## Version and compatibility

- **CLI banner:** `LZXa 1.21` — command-line compatibility target for LZX 1.21.
- **Format:** native `.lzx` only. The registered original could also decompress `.lha` / `.lzh`; LZXa does not implement LHA/LZH.
- **Interchange:** Archives produced by LZXa should extract with original LZX and vice versa for normal and merged groups. Known damaged entries in some legacy archives fail CRC on both tools.

## Frequently Asked Questions

### What is the difference between LZX, LZXa, and aLZX?

**LZX** is the 1995 Data Compression Technologies product. **LZXa** is the amigazen project name for this reimplementation. The program identifies itself as **LZXa 1.21** on the command line to signal CLI compatibility. The core function library is referred to as libalzx or simply alzx.

### Does LZXa replace my old LZX executable?

For `.lzx` archives, yes — use the same commands and options. Rename or install as you prefer; scripts that call `LZX` may need the name `lzx` or a symlink on case sensitive filesystems.

### Why reimplement instead of porting the original?

Original LZX was optimized 68k assembly and commercial/shareware sources not available under a modern open licence. A small C89 library is easier to maintain, audit, and embed, and builds with the same vbcc/ToolKit stack as other amigazen projects.

### What about multi-volume archives?

Not implemented. Original LZX planned multi-volume support for a later release; LZXa handles single-file `.lzx` archives only.

### What does LZXa not implement from original LZX?

LZXa targets **`.lzx` format compatibility** and a **CLI-compatible front end**. Several registered LZX 1.21 features are omitted or only stubbed so existing scripts and help text keep working.

**Other formats**

- **LHA / LZH decompression** — original LZX could extract `.lha` and `.lzh` archives; LZXa handles native `.lzx` only.
- **Multi-volume archives** — single-file `.lzx` archives only, as with LZX 1.21 - multi-volume was a planned LZX 2 feature that became... Microsoft .CAB files!
- **Nested archive compression** (`-Y`) — archive files inside an archive are not recompressed.

**Compression and merge groups**

- **Merge groups on write** — original LZX could pack several small files into one compressed stream (`-M` size limits). LZXa **decodes** merged groups correctly but **writes one stream per file** (no merge grouping when creating archives).
- **`af` (fast add)** — accepted; behaves like **`a`** (no separate fast-add code path).
- **`-Qf`** — sets quick compression (`-1`); original LZX also used extra RAM for a faster matcher path.

**Amiga platform integration**

- **Amiga #? wildcards** to be added in a future update
- **Amiga filenotes** as per-file comments (and **`-f`** to ignore them when adding).
- **Preserve file attributes** on extract (`-a`), **clear the archive (A) bit** on extract (`-C`), and **set the A bit** beyond the basic `-S` header flag when adding.
- **Touch extracted files** with archive timestamps (`-E`).
- **Archive empty directories** (`-e`).
- **Recursive directory scan** (`-r`) — accepted for script compatibility and implies `-x` when no path mode was given, but LZXa does **not** walk subdirectories; pass explicit file lists or shell wildcards.
- **Collect archives recursively** (`-R`).
- **Work directory** override (`-w`).
- **Asynchronous disk I/O**, **environment-variable defaults**, and **arp.library** wildcard fallbacks on AmigaDOS 1.2/1.3 are all omitted as being unnecessary in 2026.

**No-op command-line options**

These switches are parsed and ignored so LZX 1.21 command lines do not fail. They have no effect in LZXa today:

| Option | Original purpose |
|--------|------------------|
| `-a` | Preserve file attributes on extract |
| `-bi` / `-bo` | Input/output buffer sizes (KB) |
| `-c` | Confirm overwrites interactively |
| `-C` | Clear archive (A) bit on extracted files |
| `-e` | Store empty directories |
| `-E` | Set extracted file date/time from archive |
| `-f` | Ignore Amiga filenotes when adding |
| `-F` | Fast progress display mode |
| `-k` | Keep partial extractions after errors |
| `-m` | Disable interactive prompts |
| `-M` | Limit merged-group size when compressing |
| `-o` / `-O` | Add only files on/after/before a date |
| `-p` | Pause after loading |
| `-P` | Set Exec task priority |
| `-r` | Recurse into subdirectories *(see above)* |
| `-R` | Collect `.lzx` archives recursively |
| `-s` | Add only files without the A bit set |
| `-U` | Progress update rate (KB) |
| `-w` | Temporary work directory |
| `-y` | Store only if compression ratio ≥ *n*% |
| `-Y` | Compress archive files inside the archive |

**Partially implemented**

| Option / feature | LZXa behaviour |
|------------------|----------------|
| `-q` | Quiet console output; a digit suffix (update rate) is accepted but ignored |
| File comments | Comment fields in `.lzx` are preserved on rewrite; new files are added with an empty comment (no filenote import) |
| File attributes | Attribute bytes are stored in archive headers; not read from host files on add or applied to extracted files |

**LZXa-only extension**

| Option | Purpose |
|--------|---------|
| `-D` | CRC / header debug on stderr (not in original LZX 1.21 help) |

### Can I contribute?

Yes. Code, testing, documentation, and archive fixtures are welcome. See the repository and [amigazen project](https://github.com/amigazen/) for pull requests.

## Contact

- **GitHub:** https://github.com/amigazen/LZXa/
- **Web:** http://www.amigazen.com/toolkit/ (Amiga browser compatible)
- **amigazen:** toolkit@amigazen.com

## Acknowledgements

*Amiga* is a trademark of **Amiga Inc**.

**LZX** was written by **Jonathan Forbes** and **Tomi Poutanen** (© 1995 Data Compression Technologies). 

**LZXa** / **libalzx** reimplementation by the **amigazen project** (2026). Decompression logic derives from the published LZX algorithm and cross-checks against **UnLZX2** and **amiga-lzx** community work.
