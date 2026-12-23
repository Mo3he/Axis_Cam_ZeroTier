# Changelog

All notable changes to this project are documented here. Each version
links to its full release notes on GitHub.

The format is based on [Keep a Changelog](https://keepachangelog.com/).

## 1.16.18-4 - 2026-12-23

- Changes to the app; still upstream 1.16.2.
- **Security:** another website could change the app's settings through the
  browser of somebody who was logged in to the camera. Changes now need the
  header `X-ZeroTier-Action`, which other websites can't send. Scripts that change
  settings through `api/` must send it too, with any value.
  The camera's own API can still be misused this way, which Axis
  [can't change](https://www.axis.com/files/faq/Advisory_Cross-Site_Request_Forgery.pdf):
  don't open other websites while logged in as an administrator.
- A new managed gateway (a route added, changed or removed in ZeroTier Central,
  or the ManagedGateway setting) takes effect without leaving the network, so
  connections through ZeroTier stay up. Before, the app left the network and
  joined it again, which took up to three minutes on some cameras. Both the
  ACAP 4 and ACAP 3 builds; this needed a new function in the libzt patch.
- A setting changed through the camera's own API (`param.cgi`) in the moment the
  app starts is now used about 5 seconds later. Before, the app could miss it
  and work with the old value until its next restart.
- New look for the app's page, like Event Engine and the camera's own pages: a
  menu on the left (Connection, Settings, Log), the state of the VPN always at
  the top, and a layout for phones. An app that is not set up yet opens on
  Settings. All settings and functions are the same, also in the ACAP 3 build.
- Update check: it compares versions like 1.2.3-1 and 1.2.3-2 correctly, takes the
  installed version from the camera, asks GitHub at most once a day, and a version
  can be dismissed.
- The menu can be reduced to its icons, with the button at the left of the header.
- Fixed: the app could crash (signal 11) while it was being stopped.
- Asked to stop while it was still starting, as right after an update, the app
  could miss that and stop only after up to 90 seconds. It now stops at once.
- ACAP 3 package: the page now tells about a newer version. It could not read
  the version the camera shows for this package.
- After an update, the browser fetches the page's new style and script files by itself.
  Before, it could go on using the old ones, and the page looked wrong until a forced refresh.

## 1.16.18-3 - 2026-12-19

- Changes to the app; still upstream 1.16.2.
- ACAP 3 build (AXIS OS 9.x and 10.x): ported managed routes from the ACAP 4 build (new ManagedGateway setting and settings page card, route and gateway list in the status file, rejoin when the gateway changes, libzt gateway patch in `acap3/Dockerfile.libzt`), the bind fallback for the proxy ports (8080 to 8181/8282/8383, 1080 to 1081/1082/1083), the check that the network ID is 16 hex digits, and the check that a deauthorized node reports waiting for authorization. Not ported: the `[::1]` and `127.0.0.2` fallback (AXIS OS 12 and 13 web server behavior, not present on 9.x and 10.x) and the settings API on port 2202 (reverse proxies need AXIS OS 11.8 or later). The ACAP 3 base image must be rebuilt (`acap3/build.sh --build-base`).
- ACAP 4 build: when the managed gateway goes away (the route is removed in ZeroTier Central, or the ManagedGateway setting is cleared), the app now clears the old default gateway and rejoins. Before, it kept sending traffic to a gateway that was no longer there until the app was restarted.
- Stopping the VPN process now signals its whole process group (the child is started with setpgid, the bridge uses kill(-pid)), so helper processes are not left running after a stop or restart, as in the OpenVPN and OpenConnect apps.
- The config file and the custom planet file are now created owner-only (0600) from the start, instead of being tightened after they are written (both the ACAP 4 and ACAP 3 builds). A file left by an older build is tightened on the next write.

## 1.16.18-2 - 2026-12-16

- Changes to the app; still upstream 1.16.2.
- ACAP 3 build (AXIS OS 9.x and 10.x): `/local/ZeroTier_VPN/status.json` now
  needs a camera login. It showed the node ID, ZeroTier IP, network ID and
  proxy ports to anyone, because the camera protects only files that exist
  when the app is installed and the app created this one later.

## 1.16.18-1 - 2026-12-06

- Changes to the app; still upstream 1.16.2.
- Declared minimum AXIS OS (`compatibleOsVersions`) lowered from 12.10.68 to 11.11, the oldest AXIS OS the app is device-tested on. AXIS OS before 12.10 ignores the field; on 10.x the settings page cannot reach the app (reverse proxies need 11.8 or later).
- Leaving a network now deletes its cached config. libzt took ZeroTier's
  "delete" (-1) as a 4 GB write: the file was truncated instead of removed and
  the log showed "unable to write to file: …/networks.d/<network>.conf (I/O
  error)" on every leave. Write warnings now also say why a write failed.
- The node ID shown on the settings page, in the status API and in the log
  now always has its 10 digits. A node ID starting with 0 (such as
  `04b5e17880`) was shown without it (`4b5e17880`), so authorizing that ID in
  ZeroTier Central or a self-hosted controller did not match the camera, and
  it never got an address. Network IDs in the log keep their 16 digits too.
- When the camera cannot reach ZeroTier's root servers, the log now says why
  (a minute after start, then every 5 minutes): ZeroTier needs outbound UDP
  (port 9993). Before, the status stayed "Starting" with no explanation. The
  README lists the requirement.
- The `_acap3` packages (for AXIS OS before 11) failed to install with
  error 29 because their version was empty. They now carry the app version.
- The settings page links to the source code and licenses.

## 1.16.18 - 2026-11-29

- Changing the forwarded ports no longer makes the status show "waiting for
  authorization" with no ZeroTier IP for a moment; the camera never left the
  network.
- Settings can no longer hold a line break, whoever set it (settings page,
  API or `param.cgi`): the app removes it within 30 s. AXIS OS cannot read a
  line break back from a setting, so the next install or upgrade failed,
  AXIS OS removed the app, and installing it again could fail the same way.
- Update to upstream 1.16.2.
- Report a deauthorized node. The status stayed "connected" after the
  controller revoked the node; the app now shows "waiting for authorization"
  and rejoins when it is authorized again.
- Pick up managed routes added or changed after joining. A new gateway route
  now takes effect within 30 seconds, without a restart.
- Fall back to the next free proxy port as the README describes
  (8181/8282/8383 for HTTP, 1081/1082/1083 for SOCKS5) when another app holds
  the configured one.
- Reject a Network ID that is not exactly 16 hex digits, with "Invalid network
  ID" in the log, instead of waiting for authorization on a network that cannot
  exist.

## 1.16.17 - 2026-11-13

- Update to upstream 1.16.2.
- Fix HTTPS over ZeroTier on AXIS OS 13. Its web server answers `127.0.0.1` in
  plain HTTP on every port, 443 included, so HTTPS to the camera over ZeroTier
  failed. Forwarded ports and the inbound SOCKS5 proxy now connect to `[::1]`,
  which every AXIS OS version serves like the network (with TLS on 443).
  Forwarded ports fall back to `127.0.0.1` for services that listen only there
  (such as port 80 on an HTTPS-only device).
- The inbound SOCKS5 proxy no longer reaches services that listen only on
  `127.0.0.1`, such as apps' settings back ends, which have no login of their
  own; a peer on the VPN could otherwise read or change them without the
  camera's credentials. For services that listen only on IPv4 it falls back to
  `127.0.0.2`, so every service reachable from the camera's LAN stays
  reachable over the VPN.

## 1.16.16 - 2026-10-06

- Fix a memory leak that grew without limit and could exhaust the device's
  memory. libzt 1.8.10 never frees ZeroTier node, network and peer event data
  unless the app registers an event handler
  ([libzt#244](https://github.com/zerotier/libzt/issues/244), fixed upstream but
  not in any release). The app now registers one. Measured before the fix: about
  25 MB per day, reaching 915 MB after 36 days on an S3008 recorder. On devices
  with little RAM this is a likely cause of unexplained restarts. Memory now
  stays flat.

## 1.16.15 - 2026-08-21

- Update to upstream 1.16.2.
- Strip the bundled `zerotier-userspace` binary. It was shipping with ~20 MB of
  debug symbols because the strip step ran the build host's `strip`, which
  cannot read ARM binaries and failed silently. The package is now 1.4 MB
  instead of 9.1 MB.

## [1.16.14] - 2026-08-19 - Configurable forwarded ports

- Add configurable direct port forwarding, including optional SSH access on
  port 22, while retaining ports 80, 443, and 554 by default.
- Changing the forwarded ports or the proxy ports reloads the listeners in
  place instead of rejoining ZeroTier. Changing the Network ID or Managed
  Gateway rejoins without restarting the node, so peers keep their paths.
  Only the Planet File restarts the node.
- The node now keeps ZeroTier's standard UDP port 9993 across restarts instead
  of picking a random one, so peers reuse their cached path and reconnect in
  seconds rather than minutes.
- Fix: reloading no longer hangs the proxy. Listening sockets were closed from
  the main thread while accept loops were blocked on them, which deadlocks the
  userspace stack. Each accept loop now polls and closes its own socket.
- Fix: the app shuts down promptly instead of needing SIGKILL after 3 s.

## [1.16.13] - 2026-07-24 - Save settings on recorder / access-control devices

- Fix: settings can now be saved on Axis devices that do not expose
  `/axis-cgi/param.cgi`, such as recorder/NVR products (e.g. S3008) and
  access-control controllers (e.g. A1610, A1710, A1810). On these devices the
  web UI previously appeared unable to persist configuration (issue #9).
- The app now exposes a small settings endpoint at
  `/local/ZeroTier_VPN/api/settings` through a manifest reverse-proxy. The web
  UI uses `param.cgi` when available and transparently falls back to this
  endpoint when it is not, so configuration is written directly through the
  ACAP parameter store.

## [1.16.12-Signed] - 2026-07-21 - ZeroTier VPN 1.16.12 (Signed)

- Packages are now signed with the Axis ACAP signing service and install
  normally on AXIS OS 12.10 and later.
- Vendor updated to `moshe@mohome.net` with the registered vendor ID.
- The `acap3` variant remains unsigned (manifest schema v1.x).
- Upgrading from an earlier unsigned version can fail with "Couldn't
  install: app" (device log: "Vendor ID in manifest does not match the
  vendor ID of the previous version"). Back up your config, uninstall the
  old version, then install this one.

## [1.16.12] - 2026-07-16 - Fix web UI dropping to "System is getting ready"

- Fix: the web interface no longer intermittently reverts to the "System is
  getting ready" screen when accessed over the ZeroTier IP. The relay was
  applying its 10 s connect timeout to established connections, tearing down
  idle keep-alive/websocket connections after 10 s of silence (issue #7).
- TCP keepalive is now enabled on both relay sockets so peers that vanish
  without a clean close are still reaped.

## [1.16.11] - 2026-07-16 - Managed route gateway support

- Reach devices on subnets behind a ZeroTier gateway (e.g. a VMS on a routed
  LAN), not just direct ZeroTier members. The userspace stack now routes
  off-subnet traffic through a gateway member.
- Auto-detects the gateway from the network's managed routes, or set it
  explicitly via the new **Managed Routes (Advanced)** setting.
- Managed routes and the active gateway are shown in the status page for
  troubleshooting.
- Fix: changing the Network ID now cleanly restarts the service so the new
  network is always joined.

## [1.16.10] - 2026-07-07

## [1.16.9] - 2026-04-25

## [1.16.8] - 2026-04-24

## [1.16.7] - 2026-04-23

## [1.16.6] - 2026-04-17 - ZeroTier VPN v1.16.6

## [1.16.5] - 2026-04-17

## [1.16.4] - 2026-04-17

## [1.16.3] - 2026-04-15 - Custom planet file support (beta)

## [1.16.2] - 2026-04-14

## [1.16.1] - 2026-04-14

## [1.16.0] - 2026-04-13 - Latest ZeroTierOne core

## [1.14.2] - 2026-04-13 - Upgraded ZeroTierOne core

## [1.8.10] - 2026-04-13 - Userspace rewrite, no root required

## [1.12.2] - 2023-09-20 - Updated binaries

## [1.10.6] - 2023-07-07 - Static binaries from source

[1.16.11]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.11
[1.16.10]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.10
[1.16.9]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.9
[1.16.8]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.8
[1.16.7]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.7
[1.16.6]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.6
[1.16.5]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.5
[1.16.4]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.4
[1.16.3]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.3
[1.16.2]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.2
[1.16.1]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.1
[1.16.0]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.16.0
[1.14.2]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.14.2
[1.8.10]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/v1.8.10
[1.12.2]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/1.12.2
[1.10.6]: https://github.com/Mo3he/Axis_Cam_ZeroTier/releases/tag/1.10.6
