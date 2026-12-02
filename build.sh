#!/usr/bin/env sh
set -eu

REPO_ROOT=$(cd -P "$(dirname "$0")" && pwd)

# Usage: ./build.sh [aarch64|armv7hf ...] [--build-base]   (default: both)
# RUNTIME=docker|podman overrides auto-detection (docker if its daemon runs, else podman).
if [ -n "${RUNTIME:-}" ]; then
	CTR="$RUNTIME"
elif command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
	CTR=docker
elif command -v podman >/dev/null 2>&1; then
	CTR=podman
else
	echo 'Error: neither docker (with running daemon) nor podman found' >&2
	exit 1
fi
echo "==> Using container runtime: ${CTR}"

# Resolve a real (non-symlink) temp directory - Podman on macOS can't follow
# the /tmp -> /private/tmp symlink when using 'cp'.
TMPBASE=$(cd -P "${TMPDIR:-/tmp}" && pwd)

# Build flags - enable layer caching for podman (docker always caches)
BUILD_FLAGS=''
if [ "${CTR}" = 'podman' ]; then BUILD_FLAGS='--layers'; fi

# Base images are built when missing; --build-base forces a rebuild (needed after
# bumping LIBZT_VERSION, ZT_CORE_VERSION, or the SDK image version).
FORCE_BASE=0
ARCHS=''
for arg in "$@"; do
	case "$arg" in
	--build-base) FORCE_BASE=1 ;;
	*) ARCHS="${ARCHS} $arg" ;;
	esac
done
[ -z "$ARCHS" ] && ARCHS='aarch64 armv7hf'
BASE_HASH=$(cat "$REPO_ROOT/Dockerfile.libzt" "$REPO_ROOT/libzt/patch_nodeservice.py" |
	{ sha256sum 2>/dev/null || shasum -a 256; } | cut -c1-12)

for ARCH in $ARCHS; do
	# Tagged with a hash of Dockerfile.libzt and its patch, so a changed libzt
	# build (version, patches) is rebuilt instead of reusing a stale cached base.
	BASE_TAG="zerotier-libzt-base-${ARCH}:${BASE_HASH}"
	if [ "$FORCE_BASE" = '1' ] || ! ${CTR} image inspect "${BASE_TAG}" >/dev/null 2>&1; then
		echo "==> Building libzt base for ${ARCH} (one-time, ~10-20 min)..."
		${CTR} build ${BUILD_FLAGS} \
			--build-arg ARCH="${ARCH}" \
			--tag "${BASE_TAG}" \
			-f "$REPO_ROOT/Dockerfile.libzt" \
			"$REPO_ROOT"
	else
		echo "==> libzt base for ${ARCH} already built — skipping"
	fi
done

echo '==> Cleaning old .eap files...'
rm -f "$REPO_ROOT"/*.eap
rm -rf "$REPO_ROOT/debug"

for ARCH in $ARCHS; do
	echo "==> Building ${ARCH}..."
	${CTR} build ${BUILD_FLAGS} --build-arg ARCH="${ARCH}" \
		--build-arg LIBZT_BASE="zerotier-libzt-base-${ARCH}:${BASE_HASH}" \
		--tag "zerotier-vpn-${ARCH}" "$REPO_ROOT"

	echo "==> Extracting ${ARCH} .eap package..."
	CID=$(${CTR} create "zerotier-vpn-${ARCH}")
	${CTR} cp "${CID}":/opt/app/ "${TMPBASE}/${ARCH}-out"
	cp "${TMPBASE}/${ARCH}-out"/*.eap "$REPO_ROOT/"
	# Unstripped binary for symbolising crash dumps; never shipped.
	mkdir -p "$REPO_ROOT/debug"
	${CTR} cp "${CID}":/opt/debug/zerotier-userspace.unstripped \
		"$REPO_ROOT/debug/zerotier-userspace-${ARCH}.unstripped"
	${CTR} rm "${CID}" >/dev/null
	rm -rf "${TMPBASE}/${ARCH}-out"
done

echo '==> Done!'
ls -lh "$REPO_ROOT"/*.eap
