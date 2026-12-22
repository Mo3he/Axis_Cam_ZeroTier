# ZeroTier ACAP for Axis Cameras

[![Release](https://img.shields.io/github/v/release/Mo3he/Axis_Cam_ZeroTier?style=flat)](https://github.com/Mo3he/Axis_Cam_ZeroTier/releases)
[![License](https://img.shields.io/github/license/Mo3he/Axis_Cam_ZeroTier?style=flat)](LICENSE)
[![Build](https://github.com/Mo3he/Axis_Cam_ZeroTier/actions/workflows/build.yml/badge.svg)](https://github.com/Mo3he/Axis_Cam_ZeroTier/actions/workflows/build.yml)
[![Super-Linter](https://github.com/Mo3he/Axis_Cam_ZeroTier/actions/workflows/super-linter.yml/badge.svg)](https://github.com/Mo3he/Axis_Cam_ZeroTier/actions/workflows/super-linter.yml)
[![Sponsor](https://img.shields.io/badge/Sponsor%20My%20Work-EA4AAA?style=flat&logo=github&logoColor=white)](https://github.com/sponsors/Mo3he)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20A%20Coffee-FFDD00?style=flat&logo=buy-me-a-coffee&logoColor=black)](https://www.buymeacoffee.com/mo3he)

A ZeroTier VPN client that runs directly on Axis cameras as an ACAP application,
enabling secure remote access without requiring any other equipment or network
configuration. ZeroTier achieves this in a secure, simple, and lightweight way.

**[Visit the Homepage](https://axis.mohome.net/Axis_Cam_ZeroTier/)**

> **Disclaimer:** Independent, community-developed ACAP package. Not an official
> Axis product and not affiliated with, endorsed by, or supported by Axis
> Communications AB or ZeroTier, Inc. Use at your own risk.

> **ZeroTier Notice:** ZeroTier is a product of ZeroTier, Inc. This package
> independently redistributes ZeroTier components (ZeroTierOne, libzt, lwIP)
> under their respective licenses (MPL 2.0, Apache 2.0, BSD 3-Clause) and is not
> affiliated with, endorsed by, or supported by ZeroTier, Inc. For the official
> ZeroTier client, visit [zerotier.com](https://zerotier.com).

## Table of Contents

- [Overview](#overview)
- [Compatibility](#compatibility)
- [Installation](#installation)
- [Configuration](#configuration)
- [Ports & security](#ports--security)
- [How it works](#how-it-works)
- [Build from source](#build-from-source)
- [Links](#links)
- [License](#license)

## Overview

The app runs entirely in userspace using
[libzt](https://github.com/zerotier/libzt) (ZeroTier Sockets SDK + lwIP TCP/IP
stack) with ZeroTierOne 1.16.2 as the core engine, which means:

- **No root required:** runs as the standard unprivileged `sdk` ACAP user (ACAP
  4 builds).
- **Compatible with AXIS OS 9.x–10.x (ACAP 3 build, armv7hf) and 11.11–13:**
  see the Compatibility section below.
- **No kernel TUN device:** all networking is handled inside the process.

## Compatibility

| Build | AXIS OS | Architecture | Notes |
|---|---|---|---|
| ACAP 4 (native SDK) | 11.11 – 13 | aarch64 | Standard build |
| ACAP 4 (native SDK) | 11.11 – 13 | armv7hf | Standard build |
| ACAP 3 (legacy SDK) | 9.x – 10.x | armv7hf | Legacy cameras (`EmbeddedDevelopment.Version=2.x`) |

> Most cameras use the **ACAP 4** build. Use the **ACAP 3** build only on legacy
> cameras that don't support ACAP 4 (typically AXIS OS 9–10).
>
> **aarch64 cameras on AXIS OS 10.x:** no package fits. The ACAP 3 build is
> armv7hf only, and the settings page of the ACAP 4 package needs AXIS OS 11.8
> or later. Upgrade the camera to AXIS OS 11.11 LTS or later and use the ACAP 4
> build.

Tested on AXIS OS 11.11, 12.11 and 13.

## Installation

> **Signed packages:** The standard `aarch64` and `armv7hf` release packages
> are signed with the Axis ACAP signing service and install normally on AXIS OS
> 12.10 and later. The `_acap3` package for legacy cameras is unsigned.
>
> **Upgrading from an earlier version?** The signing vendor changed, so
> installing over a previously installed unsigned build can fail with
> **"Couldn't install: app"** (device log: *"Vendor ID in manifest does not
> match the vendor ID of the previous version"*). To upgrade: back up your app
> configuration, **uninstall** the old version, then install the signed one.

Download the `.eap` for your camera from the
[latest release](https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/latest) and
install via the camera's web interface under **Apps -> Add app**.

The settings page tells when there is a newer version. For that, the browser that
shows the page (not the camera) asks GitHub for the newest release, at most once a day
and when you press *Check for updates*. GitHub then sees your browser's IP address
and the camera's address as you typed it (`Origin`, for example `http://192.168.1.50`).

## Configuration

### Via the web UI

1. Start the app.
2. Go to the app's settings page (dots menu -> Settings).
3. Enter your **ZeroTier Network ID** (16-character hex string from
   [my.zerotier.com](https://my.zerotier.com)).
4. *(Optional)* Set **Direct Forward Ports** to a comma-separated list such as
  `80,443,554,22` to expose additional camera services directly on the
  ZeroTier IP. The default is `80,443,554`.
5. *(Optional)* If using a **private ZeroTier planet** (self-hosted root server),
   upload your planet file using the **Planet File** field. Leave it empty to use
   the default ZeroTier public infrastructure.
6. *(Optional)* Change the **HTTP / HTTPS Proxy Port** (default `8080`) or the
   **Outbound SOCKS5 Port** (default `1080`) if another app already uses them.
   The proxies reload with the new port when you save, without leaving the
   network.
7. Click **Open** to view the status page and logs.
8. **Authorize the device:** go to [ZeroTier Central](https://my.zerotier.com)
   (or your private controller), find the camera's Node ID in your network
   members, and check the "Auth" box.

### Via the Axis parameter API

The Network ID can be set programmatically using the camera's `param.cgi`
endpoint.

**Read the current Network ID:**

```sh
curl --digest -u <username>:<password> \
  'http://<device-ip>/axis-cgi/param.cgi?action=list&group=root.ZeroTier_VPN.NetworkID'
```

**Set a new Network ID:**

```sh
curl --digest -u <username>:<password> \
  --data 'action=update&root.ZeroTier_VPN.NetworkID=<16-char-hex-id>' \
  'http://<device-ip>/axis-cgi/param.cgi'
```

**Clear the Network ID** (disconnects from ZeroTier):

```sh
curl --digest -u <username>:<password> \
  --data 'action=update&root.ZeroTier_VPN.NetworkID=' \
  'http://<device-ip>/axis-cgi/param.cgi'
```

A successful response returns `OK`. The app detects the parameter change and
reconnects automatically, no restart required. Once authorized, the camera will
receive a ZeroTier IP address and all proxies and port forwarders will start
automatically. When uninstalling the ACAP, all changes and files are removed from
the camera.

### Reaching routed subnets (managed routes)

By default the camera can talk to other ZeroTier members directly. To let the
camera reach devices on a **routed network behind a ZeroTier gateway** (for
example a VMS or NVR on a separate LAN/VLAN), the app can route camera-initiated
traffic for those subnets through the gateway.

Requirements:

- A **managed route** must be defined in your ZeroTier network config
  (`<subnet> via <gateway-member-ip>`). This is configured in the controller:
  ZeroTier Central (a plan that permits custom routes) or a self-hosted
  controller. ZeroTier will not carry traffic to a subnet that has no managed
  route, regardless of the app.
- A ZeroTier member on the target network acting as the gateway for that subnet.

Both builds support managed routes. The status page shows the installed routes
and the active gateway in each.

Usage: open the app's settings page -> **Managed Routes (Advanced)**.

- Leave the gateway field **blank** to auto-detect it from the network's managed
  routes (recommended).
- Or enter the gateway member's ZeroTier IP explicitly.

The installed managed routes and the active gateway are shown on the status page
for troubleshooting. The gateway can also be set through the parameter API:

```sh
curl --digest -u <username>:<password> \
  --data 'action=update&root.ZeroTier_VPN.ManagedGateway=<gateway-ip>' \
  'http://<device-ip>/axis-cgi/param.cgi'
```

## Ports & security

Once connected, the camera is reachable from the ZeroTier network via:

| Service | Address | Purpose |
|---|---|---|
| Direct port forwarding | `<zerotier-ip>:configured ports` | Selected camera services over ZeroTier; defaults to HTTP, HTTPS, and RTSP (`80,443,554`) |
| Inbound SOCKS5 | `<zerotier-ip>:1080` | Reach camera ports from the ZeroTier network, except services bound to `127.0.0.1` only |
| Outbound HTTP CONNECT | `127.0.0.1:8080` * | Camera -> ZeroTier for HTTP/HTTPS |
| Outbound SOCKS5 | `127.0.0.1:1080` * | Camera -> ZeroTier for SOCKS5-aware apps |
| Settings API | `127.0.0.1:2202` | The settings page's API in the ACAP 4 build, reached through the camera's reverse proxy (admin only) |

\* *If another VPN ACAP is already listening on port 8080 or 1080, ZeroTier VPN
automatically falls back to the next available port (8181/8282/8383 for HTTP,
1081/1082/1083 for SOCKS5). The actual port in use is shown in the web UI under
**Proxy Addresses**.*

> **Network requirement:** the camera must be able to send UDP to the internet
> (ZeroTier uses port 9993) to reach ZeroTier's root servers. On a network that
> blocks outbound UDP the status stays **Starting** and the log warns "Still
> offline … ZeroTier needs outbound UDP". Unlike the ZeroTier desktop client,
> the embedded library has no TCP fallback.

> **Security:** the direct port forwarders and inbound SOCKS5 are reachable by
> any authorized member of your ZeroTier network. Control access with ZeroTier's
> member authorization and flow rules, and keep the camera behind its normal
> authentication.

## How it works

- **Direct port forwarding:** the configured ports (by default 80 (HTTP), 443
  (HTTPS), and 554 (RTSP)) on the ZeroTier IP are transparently forwarded to
  the camera's local services. Point your browser or RTSP client directly at
  the ZeroTier IP. Every configured port is reachable by authorized ZeroTier
  members. In the ACAP 4 build, forwarded connections reach the camera on
  `[::1]`, because the AXIS OS 13 web server answers `127.0.0.1` in plain HTTP
  on every port, 443 included. The ACAP 3 build forwards to `127.0.0.1`: it runs only on AXIS OS 9.x and 10.x, where the web server has no such per-address behavior, so it has no `[::1]` or `127.0.0.2` fallback. It also has no settings API on port 2202, because reverse proxies need AXIS OS 11.8 or later; its settings page uses `param.cgi`.
- **Inbound SOCKS5 on `<zerotier-ip>:1080`:** configure any SOCKS5-aware client
  to use `<zerotier-ip>:1080` for access to any camera port from the ZeroTier
  network.
- **Outbound HTTP CONNECT proxy on `127.0.0.1:8080`:** routes camera-initiated
  HTTP/HTTPS traffic out through ZeroTier.
- **Outbound SOCKS5 on `127.0.0.1:1080`:** routes camera-initiated TCP
  connections out through ZeroTier for apps that support SOCKS5.

## Build from source

Requires Docker or Podman. The build scripts auto-detect which is available. Two
separate build scripts cover the two SDK generations.

The slow step (cloning and compiling
[libzt](https://github.com/zerotier/libzt), ZeroTierOne) is isolated into a
**base image** that is built once and reused on every subsequent rebuild. After
the first run, rebuilding after a code change takes under a minute.

**ACAP 4 native SDK (AXIS OS 11.11+, aarch64 + armv7hf):**

```sh
./build.sh
```

**ACAP 3 SDK (AXIS OS 9.x – 10.x, armv7hf only):**

```sh
./acap3/build.sh
```

To force a rebuild of the libzt base images (e.g. after upgrading libzt or the
SDK version), pass `--build-base`:

```sh
./build.sh --build-base
./acap3/build.sh --build-base
```

## Links

- [ZeroTier](https://zerotier.com/)
- [ZeroTier GitHub](https://github.com/zerotier)
- [libzt (ZeroTier Sockets SDK)](https://github.com/zerotier/libzt)
- [Axis Communications](https://www.axis.com/)

## License

The packaging code in this repository is licensed under BSD 3-Clause (see
[LICENSE](LICENSE)). Bundled upstream components (ZeroTierOne MPL-2.0, libzt
Apache-2.0, lwIP BSD) are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
