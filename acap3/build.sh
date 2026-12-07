#!/usr/bin/env sh
set -eu

REPO_ROOT=$(cd -P "$(dirname "$0")" && pwd)
# The acap3 eap is placed in the parent repo root alongside the other eaps
PARENT_ROOT=$(cd -P "$(dirname "$0")/.." && pwd)
# Read from package.conf so the filename cannot drift from the packaged version.
VERSION=$(sed -n 's/^VERSION=//p' "${REPO_ROOT}/app/package.conf")

if command -v docker >/dev/null 2>&1 && docker info >/dev/null 2>&1; then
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

# The base image is built when missing (its tag follows Dockerfile.libzt);
# --build-base forces a rebuild.
FORCE_BASE=0
for arg in "$@"; do
	[ "$arg" = '--build-base' ] && FORCE_BASE=1
done

# Tagged with a hash of Dockerfile.libzt and its patch, so a changed libzt build is rebuilt.
BASE_HASH=$(cat "$REPO_ROOT/Dockerfile.libzt" "$PARENT_ROOT/libzt/patch_nodeservice.py" |
	{ sha256sum 2>/dev/null || shasum -a 256; } | cut -c1-12)
BASE_TAG="zerotier-libzt-base-acap3:${BASE_HASH}"
if [ "$FORCE_BASE" = '1' ] || ! ${CTR} image inspect "${BASE_TAG}" >/dev/null 2>&1; then
	echo '==> Building libzt base for ACAP 3 armv7hf (one-time, ~10-20 min)...'
	${CTR} build ${BUILD_FLAGS} \
		--tag "${BASE_TAG}" \
		-f "$REPO_ROOT/Dockerfile.libzt" \
		"$PARENT_ROOT"
else
	echo '==> libzt base for ACAP 3 already built — skipping'
fi

echo '==> Cleaning old .eap files...'
rm -f "$PARENT_ROOT"/*_acap3.eap

echo '==> Building ACAP 3 armv7hf (for AXIS OS 9.x / 10.x cameras)...'
${CTR} build ${BUILD_FLAGS} --build-arg LIBZT_BASE="${BASE_TAG}" --tag 'zerotier-vpn-acap3-armv7hf' "$REPO_ROOT"

echo '==> Extracting .eap package...'
CID=$(${CTR} create 'zerotier-vpn-acap3-armv7hf')
${CTR} cp "${CID}":/opt/app/ "${TMPBASE}/acap3-out"
# Unstripped binary for symbolising crash dumps; never shipped.
mkdir -p "$PARENT_ROOT/debug"
${CTR} cp "${CID}":/opt/debug/zerotier-userspace.unstripped \
	"$PARENT_ROOT/debug/zerotier-userspace-acap3.unstripped"
# Rename to consistent naming scheme regardless of what create-package.sh calls it
find "${TMPBASE}/acap3-out" -name '*.eap' -exec cp {} \
	"$PARENT_ROOT/ZeroTier_VPN_$(echo "${VERSION}" | tr '.' '_')_armv7hf_acap3.eap" \;
${CTR} rm "${CID}" >/dev/null
rm -rf "${TMPBASE}/acap3-out"

echo '==> Done!'
ls -lh "$PARENT_ROOT"/*.eap
