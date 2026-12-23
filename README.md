# M-Pocket v0.4.0-beta1 — beta

This beta is based on v0.3.0-beta1. The related TEST build received a device startup smoke test; full physical-device feature testing remains outstanding.

## New controls

- **K** opens actions for Reply, Like, Boost, Bookmark and View Profile. Bookmark depends on the server and token permissions.
- In settings, **8** toggles focus mode. The preference is saved.
- In the image viewer, **1/2** zoom, **A/D** pan horizontally, **F/X** pan vertically and **Z/C** switch attachments.

The latest home timeline is saved privately for up to seven days and at most 20 posts. Offline mode displays the refresh time. The cache is cleared on sign-out or account change; actions are not queued offline.

## Known unfinished work

Full-screen image layout, detailed failure/retry handling, a complete accessibility/320×170 review and additional regression testing are still needed. The regular package has not yet received a physical-device feature test.

## v0.3 baseline notes

M-Pocket is a Mastodon client for the Cardputer Zero. This beta package installs as `m-pocket`.

**Saved data:** The app stores its login and settings in `~/.config/m-pocket/` (or under `XDG_CONFIG_HOME`).

## Install on Cardputer Zero

Download the ARM64 `.deb` from the [v0.4.0-beta1 GitHub release](https://github.com/DavisW9/M-Pocket/releases/tag/v0.4.0-beta1), then install it with `sudo apt install ./m-pocket_0.4.0.beta1_arm64.deb` and open M-Pocket in the launcher.

## Build the package

The default build targets the Cardputer Zero (Linux ARM64) and requires CMake 3.20+, an AArch64 Linux cross compiler, Python 3.9+, LVGL 9.5.0, and the Cardputer BSP v0.0.4. Set `CM0_SDK_ROOT` to your extracted BSP directory.

```sh
cmake -S . -B build-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/cardputer-toolchain.cmake" \
  -DCM0_SDK_ROOT=/absolute/path/to/sdk_bsp \
  -DCM0_ALLOW_FETCH_DEPS=OFF \
  -DPOCKET_TEST_BUILD=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-arm64 -j 4
DESTDIR="$PWD/stage" cmake --install build-arm64
python3 packaging/build_deb.py stage m-pocket_0.4.0~beta1_arm64.deb
```

Install the resulting package on a Cardputer Zero and open **M-Pocket** from the launcher.

Press **M** on a post with images to open its attachments; use **Z/C** to switch images and tap **Esc** to return. Reveal a content warning before opening the images. The image viewer requires the Debian package `python3-pil`, which is listed as a package dependency.

The app includes Noto glyphs for extended Latin, Greek, Cyrillic, Canadian Aboriginal syllabics, Old Italic and Gothic. This does not cover every Unicode character or emoji. The generated fonts use Noto Sans, Noto Sans Canadian Aboriginal, Noto Sans Old Italic and Noto Sans Gothic from [Noto Fonts](https://github.com/notofonts/noto-fonts), under the SIL Open Font License in `src/fonts/OFL.txt`.

## Tests

```sh
python3 -m unittest discover -s tests -p '*service*.py'
cmake -S . -B build-tests -DPOCKET_BUILD_TESTS=ON
cmake --build build-tests -j 4
ctest --test-dir build-tests --output-on-failure
```

Do not commit access tokens, saved sessions, registration credentials, or local build artifacts. The `callback-service` directory is included as source; publishing it is a separate operation.

## Keyboard controls

In the feed, press **I** for the current conversation, **G** for favorites, **J** for notifications, **U** to search accounts, or **E** to manage your own post. Use **Z/C** to move between items and **Esc** to go back. In an account profile, **F** follows or unfollows.

In settings, **7** toggles reduced animations, **1** changes light or dark mode and **6** cycles red, orange, yellow, green, blue, and purple. Both settings are saved. The app requires the additional permissions requested at sign-in for notifications, favorites, and follows. Posts with polls cannot be edited in this build because saving could reset votes.
