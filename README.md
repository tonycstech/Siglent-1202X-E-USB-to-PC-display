# Scope Display
Requires VISA runtime drivers 5.4 or above installed from https://www.ni.com/en/support/downloads/drivers/download.ni-visa.html#306013
Shows the whole screen of a Siglent SDS1202X-E oscilloscope in a window for OBS, next to UT61E Display.

- `build.sh` builds `build/Scope-Display.exe` (64-bit) on Linux with `g++-mingw-w64-x86-64`.
- `src/link.h` asks the scope for its screen (`SCDP`) over USB (any 64-bit VISA package, loaded while running) or the network (port 5025).
- `src/bmp.h` reads the picture, `src/main.cpp` is the window, `src/web.h` serves the overlay for an OBS Browser source
  at http://127.0.0.1:6162/ (with frame) and `/screen` (scope screen only). It listens on this computer only.
- `tests/` holds a pretend VISA library, a pretend network scope and the page test.

Settings are kept in `config.ini` and connection details in `scope-log.txt`, both next to the program.
A picture is 768,067 bytes. The scope's USB port reports 64-byte packets (USB full speed), so expect about one picture a second there.
![Alt text describing the screenshot](preview.jpg)
