"""Patches libzt's state writer (src/NodeService.cpp/.hpp, run in the libzt checkout).

ZeroTier's core passes the length of a state object as int, -1 meaning "delete"
(a network config when the node leaves the network). libzt declares it
unsigned int, so -1 became 4294967295: `len >= 0` always held, the file was
truncated instead of removed, and fwrite(NULL, ...) failed with "unable to
write to file: ... (I/O error)". Take it as int, so deletes delete, and say why
a write fails.
"""
import re


def patch(path, old, new, count=1):
    s = open(path).read()
    s, n = re.subn(old, new, s)
    assert n == count, f"{path}: expected {count} match(es) for {old!r}, found {n}"
    open(path, "w").write(s)


patch("src/NodeService.hpp",
      r"void nodeStatePutFunction\(enum ZT_StateObjectType type, const uint64_t id\[2\], "
      r"const void\* data, unsigned int len\);",
      "void nodeStatePutFunction(enum ZT_StateObjectType type, const uint64_t id[2], const void* data, int len);")
patch("src/NodeService.cpp",
      r"(void NodeService::nodeStatePutFunction\(\s*enum ZT_StateObjectType type,\s*"
      r"const uint64_t id\[2\],\s*const void\* data,\s*)unsigned int len\)",
      r"\1int len)")
patch("src/NodeService.cpp",
      r'if \(fwrite\(data, len, 1, f\) != 1\)\s*'
      r'fprintf\(\s*stderr,\s*"WARNING: unable to write to file: %s \(I/O "\s*"error\)" ZT_EOL_S,\s*p\);',
      'if (len > 0 && fwrite(data, len, 1, f) != 1)\n'
      '                fprintf(stderr, "WARNING: unable to write to file: %s (%s, %d bytes)" ZT_EOL_S,\n'
      '                        p, strerror(errno), len);')
s = open("src/NodeService.cpp").read()
open("src/NodeService.cpp", "w").write("#include <cerrno>\n#include <cstring>\n" + s)
