# Built on the pre-built libzt base so code-only rebuilds skip the slow clone and
# cmake steps. Build the base first with:  sh acap3/build.sh --build-base
# build.sh passes the base tagged with a hash of Dockerfile.libzt.
ARG LIBZT_BASE=zerotier-libzt-base-acap3
FROM $LIBZT_BASE

COPY ./app /opt/app/
# copy the repo LICENSE so create-package.sh can find it
COPY ./LICENSE /opt/app/LICENSE
WORKDIR /opt/app

# AXIS OS sends no caching rules with the .js and .css files, so after an update a
# browser could go on using those of the version before. The pages therefore ask
# for them with a fingerprint of the page files behind the name.
RUN v=$(find /opt/app/html -type f | LC_ALL=C sort | xargs cat | md5sum | cut -c1-8) && \
    find /opt/app/html -name '*.html' -exec sed -i -E "s/((href|src)=\"[^\":?#]+\.(js|css))\"/\1?v=$v\"/g" {} + && \
    grep -rqF "?v=$v" /opt/app/html

# ACAP 2.x firmware expects the settings page at the app root, not in html/
RUN cp html/index.html html/style.css html/page.js html/menu.js html/update.js .
# Shipped in the package so the camera asks for a login (proxy.c writes the target).
RUN ln -sf ../localdata/status.json html/status.json

# The version is stored directly in package.conf, not injected at build time.

# Build the main ACAP binary (config_bridge.c)
RUN . /opt/axis/acapsdk/environment-setup* && make

RUN . /opt/axis/acapsdk/environment-setup* && \
    mkdir -p lib && \
    CC_BIN=$(echo $CC | awk '{print $1}') && \
    $CC_BIN --sysroot=$SDKTARGETSYSROOT -O2 -g -Wall -std=gnu11 \
        -I/tmp/libzt/include \
        proxy/proxy.c \
        /tmp/libzt/build/lib/libzt.a \
        -lstdc++ -lpthread -lm \
        -static \
        -o lib/zerotier-userspace && \
    chmod 755 lib/zerotier-userspace
# Must be the SDK's cross strip: the host `strip` cannot read ARM ELF and failed
# silently here, leaving ~19 MB of symbols (90% of the binary) in the package.
# The unstripped copy lives outside /opt/app so it stays out of the .eap.
RUN mkdir -p /opt/debug && \
    cp lib/zerotier-userspace /opt/debug/zerotier-userspace.unstripped
RUN . /opt/axis/acapsdk/environment-setup* && \
    "${STRIP:?SDK environment did not set STRIP}" lib/zerotier-userspace

# ACAP 2.x (EmbeddedDevelopment 2.x) firmware rejects some package.conf values
# create-package.sh writes, e.g. APPTYPE="native" instead of the arch; repack.
# The version is read first: create-package.sh rewrites package.conf without VERSION=,
# and a package with empty APP*VERSION fields is refused by the camera (upload error 13).
# The -4 of 1.16.18-4 is left out: the camera would list 1.16-18-4, which the page's update check can't read.
RUN . /opt/axis/acapsdk/environment-setup* && \
    PKGVER=$(sed -n 's/^VERSION=//p' package.conf) && \
    [ -n "$PKGVER" ] || { echo 'package.conf has no VERSION=' >&2; exit 1; } && \
    create-package.sh && \
    EAP=$(ls *.eap) && \
    MAJOR=$(echo $PKGVER | cut -d. -f1) && \
    MINOR=$(echo $PKGVER | cut -d. -f2) && \
    MICRO=$(echo ${PKGVER%%-*} | cut -d. -f3) && \
    mkdir -p /tmp/eapfix && tar -xzf "$EAP" -C /tmp/eapfix && \
    sed -i \
        -e 's/APPTYPE="native"/APPTYPE="armv7hf"/' \
        -e 's/LICENSENAME="Available"/LICENSENAME="None"/' \
        -e 's/APPUSR="sdk"/APPUSR="root"/' \
        -e 's/APPGRP="sdk"/APPGRP="root"/' \
        -e 's/STARTMODE="never"/STARTMODE="respawn"/' \
        -e "s/^APPMAJORVERSION=.*/APPMAJORVERSION=\"$MAJOR\"/" \
        -e "s/^APPMINORVERSION=.*/APPMINORVERSION=\"$MINOR\"/" \
        -e "s/^APPMICROVERSION=.*/APPMICROVERSION=\"$MICRO\"/" \
        -e 's/^REQEMBDEVVERSION=.*/REQEMBDEVVERSION="2.0"/' \
        /tmp/eapfix/package.conf && \
    tar -czf "$EAP" -C /tmp/eapfix . && \
    rm -rf /tmp/eapfix
