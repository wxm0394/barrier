# Barrier (Modernized Fork)

[![CI](https://github.com/wxm0394/barrier/actions/workflows/ci.yml/badge.svg)](https://github.com/wxm0394/barrier/actions/workflows/ci.yml)
[![Release](https://github.com/wxm0394/barrier/actions/workflows/release.yml/badge.svg)](https://github.com/wxm0394/barrier/actions/workflows/release.yml)

**Barrier** is open-source KVM software that lets you share a single mouse, keyboard, and clipboard across multiple Linux, macOS, and Windows machines over your local network.

This fork (`wxm0394/barrier`) modernizes upstream `debauchee/barrier` for current operating systems:

- **Qt6 + C++17 + OpenSSL 3** across Linux, macOS, and Windows (removed legacy Qt5 and vendored OpenSSL 1.0.2l).
- **Native Linux Wayland support** via `libei` and `xdg-desktop-portal` (input capture, remote desktop, clipboard sync, and persistent `XdpRestoreToken` so you aren't prompted on every reconnect).
- **Low-latency, resilient networking**: `5s` default connect timeout, fast reconnect backoff (`0.5s → 1s → 2s → 5s`), kernel TCP keepalive + `TCP_USER_TIMEOUT` + `IPTOS_LOWDELAY`, and configurable timeouts in both CLI (`--connect-timeout`, `--keepalive-timeout`) and GUI.
- **Security hardening**: `0600` atomic PEM key generation, 63-bit random certificate serials, `SSL_OP_NO_COMPRESSION`, and one-click SHA-256 fingerprint copy.
- **Improved Qt6 GUI/UX**: live session backend/TLS badge (e.g. `[Wayland (libei) · TLS]`), single-click tray restore, GUI timeout settings, and one-click Wayland permission reset.

---

## Downloads

Pre-built binaries and `SHA256SUMS.txt` are published on the [GitHub Releases](https://github.com/wxm0394/barrier/releases) page:

| Platform | Package | Notes |
| --- | --- | --- |
| **Linux (x86_64)** | `.deb` / `.AppImage` / `.tar.gz` | Supports both Wayland (`libei` + `xdg-desktop-portal`) and X11. |
| **macOS** | `.dmg` | Ad-hoc signed `Barrier.app` (runs natively on Intel and via Rosetta 2 on Apple Silicon). |
| **Windows (x64)** | portable `.zip` | Self-contained bundle with Qt6, OpenSSL 3, and MSVC runtime DLLs. |

### First-Run Notes

- **Linux (Wayland)**: On first start, approve the desktop portal prompt once; the restore token is saved automatically (`0600`) for future sessions. You can revoke/reset it anytime in **Settings → Reset Wayland Permissions**.
- **macOS**: Because the `.dmg` uses ad-hoc signing (not Apple notarized), if Gatekeeper warns on first launch, run:
  ```bash
  xattr -dr com.apple.quarantine /Applications/Barrier.app
  ```
  Then grant **Accessibility** permission under *System Settings → Privacy & Security → Accessibility*.
- **Windows**: Extract the `.zip` archive anywhere and launch `barrier.exe`. Allow local network access when prompted by Windows Defender Firewall.

---

## Building from Source

### Linux (Ubuntu 24.04 / Debian)

```bash
sudo apt-get install -y \
  cmake ninja-build pkg-config \
  qt6-base-dev qt6-tools-dev qt6-tools-dev-tools qt6-wayland \
  libssl-dev libcurl4-openssl-dev libavahi-compat-libdnssd-dev \
  libx11-dev libxtst-dev libxext-dev libxrandr-dev libxinerama-dev libxi-dev \
  libei-dev libportal-dev libglib2.0-dev libxkbcommon-dev \
  libgtest-dev libgmock-dev

cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBARRIER_USE_EXTERNAL_GTEST=ON \
  -DBARRIER_BUILD_GUI=ON \
  -DBARRIER_BUILD_LIBEI=ON \
  -DBARRIER_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### macOS

```bash
brew install cmake ninja qt@6 openssl@3 googletest

QT6_PREFIX="$(brew --prefix qt@6)"
OPENSSL_PREFIX="$(brew --prefix openssl@3)"
GTEST_PREFIX="$(brew --prefix googletest)"
export PATH="${QT6_PREFIX}/bin:${PATH}"

cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="${QT6_PREFIX};${GTEST_PREFIX}" \
  -DOPENSSL_ROOT_DIR="${OPENSSL_PREFIX}" \
  -DBARRIER_USE_EXTERNAL_GTEST=ON \
  -DBARRIER_BUILD_GUI=ON \
  -DBARRIER_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Windows (x64 MSVC + vcpkg + Qt6)

From a **Developer PowerShell for VS**:

```powershell
vcpkg install openssl:x64-windows gtest:x64-windows

cmake -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_INSTALLATION_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DCMAKE_PREFIX_PATH="$env:QT_ROOT_DIR" `
  -DBARRIER_USE_EXTERNAL_GTEST=ON `
  -DBARRIER_BUILD_GUI=ON `
  -DBARRIER_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

---

## License

Barrier is released under the GNU General Public License v2 (with OpenSSL exception). See [LICENSE](LICENSE) for details.
