"""Patches libzt (run in the libzt checkout): the state writer in
src/NodeService.cpp/.hpp, and a new function in src/VirtualTap.cpp.

ZeroTier's core passes the length of a state object as int, -1 meaning "delete"
(a network config when the node leaves the network). libzt declares it
unsigned int, so -1 became 4294967295: `len >= 0` always held, the file was
truncated instead of removed, and fwrite(NULL, ...) failed with "unable to
write to file: ... (I/O error)". Take it as int, so deletes delete, and say why
a write fails.

zts_set_default_gw4() changes lwIP's IPv4 default gateway on the interfaces
that exist now. libzt sets it only when it creates an interface, so without
this a changed gateway means leaving the network and joining it again.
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

with open("src/VirtualTap.cpp", "a") as f:
    f.write(r"""
/* gw: an IPv4 address, or NULL or "" for no gateway. Returns the number of
   interfaces changed, or -1 when gw is not an address. */
extern "C" int zts_set_default_gw4(const char* gw)
{
    bool on = gw && gw[0];
    ip4_addr_t addr;
    IP4_ADDR(&addr, 127, 0, 0, 1); /* what libzt uses for "none" */
    if (on && ! ip4addr_aton(gw, &addr)) {
        return -1;
    }
    int changed = 0;
    LOCK_TCPIP_CORE();
    struct netif* n;
    NETIF_FOREACH(n)
    {
        if (ip4_addr_isany_val(*netif_ip4_addr(n)) || ip4_addr_isloopback(netif_ip4_addr(n))) {
            continue; /* the IPv6 interface, or loopback */
        }
        netif_set_gw(n, &addr);
        if (on) {
            netif_set_up(n);
            netif_set_link_up(n);
            netif_set_default(n);
        }
        else if (netif_default == n) {
            netif_set_default(NULL);
        }
        changed++;
    }
    UNLOCK_TCPIP_CORE();
    return changed;
}
""")
