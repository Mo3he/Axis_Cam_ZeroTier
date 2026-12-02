"""Patches libzt's src/NodeService.cpp (run in the libzt checkout).

Its state writer reported every failed write as "unable to write to file: ...
(I/O error)" without the reason, and an empty state object (zero bytes) as a
failure too. Say why, and how much was being written.
"""
import re

PATH = "src/NodeService.cpp"
s = open(PATH).read()
pattern = re.compile(
    r'if \(fwrite\(data, len, 1, f\) != 1\)\s*'
    r'fprintf\(\s*stderr,\s*"WARNING: unable to write to file: %s \(I/O "\s*"error\)" ZT_EOL_S,\s*p\);')
s, n = pattern.subn(
    'if (len > 0 && fwrite(data, len, 1, f) != 1)\n'
    '                fprintf(stderr, "WARNING: unable to write to file: %s (%s, %d bytes)" ZT_EOL_S,\n'
    '                        p, strerror(errno), len);', s)
assert n == 1, "NodeService.cpp: state writer not found"
s = "#include <cerrno>\n#include <cstring>\n" + s
open(PATH, "w").write(s)
