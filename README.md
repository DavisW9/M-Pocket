# M-Pocket

An open-source Mastodon client for the **M5Stack Cardputer Zero**. Read your timeline, post, reply, boost, and browse the fediverse from its 320 × 170 screen.

**Current beta: [v0.4.5-beta2](https://github.com/DavisW9/M-Pocket/releases/tag/v0.4.5-beta2)** · [Cardputer App Store listing](https://cardputer.cc/#/apps/MPKT) · [Report a bug](https://github.com/DavisW9/M-Pocket/issues)

## What's new in v0.4.5-beta2

- Render many common emoji in monochrome and keep long account names from overlapping posts.
- Improve Unicode typing, long-post review, cached timeline behavior and feed paging.
- Preserve sign-in when reselecting the current server and clear old account views when signing out or switching accounts.
- Reduce JPEG memory use and improve keyboard shortcut hints.

QR bookmark permission requires a separately deployed callback update and a new sign-in.

## What's new in v0.4.5-beta1

- Profiles show follower, following and post counts where available; press **P** to browse recent posts.
- Large text also applies to profiles, account results and notifications.
- Offline settings let you inspect, disable or clear the timeline cache.

## What's new in v0.4.0-beta1

- **Offline timeline:** Read up to 20 recently cached home posts without Wi-Fi. The app shows when the cache was last refreshed. Posts are retained for up to seven days.
- **Quick actions:** Press **K** on a post for Reply, Like, Boost, Bookmark and View Profile. Bookmarks depend on server support and your token's permissions.
- **Image viewer:** Zoom and pan attached images and move between attachments.
- **Focus mode:** Reduce interface elements to give posts more reading space. Your preference is saved.

M-Pocket also supports saved login, post and account search, notifications, favorites, replies, boosts, content warnings, following accounts, and editing or deleting your own posts. Editing posts with polls is disabled. Server support and account permissions can affect some features.

## Install

This package is for **Cardputer Zero running Linux ARM64**. It is not firmware for the original ESP32 Cardputer or Cardputer ADV.

Download the [v0.4.5-beta2 ARM64 package](https://github.com/DavisW9/M-Pocket/releases/download/v0.4.5-beta2/m-pocket_0.4.5.beta2_arm64.deb), or run this on your Cardputer:

```sh
wget -qO /tmp/m-pocket.deb https://github.com/DavisW9/M-Pocket/releases/download/v0.4.5-beta2/m-pocket_0.4.5.beta2_arm64.deb && sudo apt install -y /tmp/m-pocket.deb
```

Open **M-Pocket** from the launcher. If it doesn't appear immediately, reopen the launcher. The [Cardputer App Store listing](https://cardputer.cc/#/apps/MPKT) may offer a different version.

## Sign in

Connect the Cardputer to Wi-Fi, press **S** to choose your Mastodon server, then press **L** to display a QR code. Scan it with your phone and approve access on your server. You may need to sign in on your phone first.

If QR sign-in is unavailable, press **A** to use an access token. Enter a token created on your server, not your account password. Available features depend on the token's permissions and your server.

## Controls

| Key | Action |
| --- | --- |
| **Z / C** | Previous / next post |
| **F / X** | Scroll up / down |
| **R** | Refresh the timeline |
| **K** | Open quick actions for the selected post |
| **N / P** | Compose a new post / reply |
| **V / B** | Like / boost; press again to undo |
| **W** | Reveal or hide a content warning |
| **M** | Open an attached image |
| **I / G / J** | Conversation / favorites / notifications |
| **Q / U** | Search posts / accounts |
| **E** | Edit or delete your own post |
| **O** | Open settings |
| **Esc** | Go back; hold for three seconds to exit from the feed |

In the image viewer, use **1 / 2** to zoom, **A / D** to pan horizontally, **F / X** to pan vertically and **Z / C** to switch attachments. In settings, **1** switches light/dark, **2** changes text size, **6** cycles colors, **7** toggles reduced animations and **8** toggles focus mode.

## Offline data and privacy

M-Pocket saves the most recent home timeline locally for the signed-in session. It preserves post visibility, clears the cache when you sign out or switch accounts, and does not queue actions to send later. The app also stores your login and settings under `~/.config/m-pocket/` (or `$XDG_CONFIG_HOME/m-pocket/`).

The local data is not encrypted by M-Pocket, so anyone with access to your Linux account or unencrypted device storage may be able to read it. QR sign-in uses the M-Pocket callback service; timeline requests go directly to your Mastodon server.

## Build and test

Building for the device requires CMake 3.20+, an AArch64 Linux cross compiler, Python 3.9+, and the Cardputer BSP v0.0.4. LVGL is included in `vendor/lvgl`.

```sh
cmake -S . -B build-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/cardputer-toolchain.cmake" \
  -DCM0_SDK_ROOT=/absolute/path/to/sdk_bsp \
  -DCM0_ALLOW_FETCH_DEPS=OFF \
  -DPOCKET_TEST_BUILD=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-arm64 -j 4
DESTDIR="$PWD/stage" cmake --install build-arm64
python3 packaging/build_deb.py stage 'm-pocket_0.4.5~beta1_arm64.deb'
```

For host tests (including image tests, which require Pillow):

```sh
python3 -m unittest discover -s tests -p '*service*.py'
cmake -S . -B build-tests -DPOCKET_BUILD_TESTS=ON
cmake --build build-tests -j 4
ctest --test-dir build-tests --output-on-failure
```

The related TEST build passed a Cardputer startup smoke test and simulated offline-cache and settings checks. Full physical keyboard, real-account, image and accessibility testing remains outstanding. M-Pocket includes Noto fonts under the [SIL Open Font License](src/fonts/OFL.txt); the app itself is [MIT licensed](LICENSE).
