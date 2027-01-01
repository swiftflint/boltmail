# The Boltmail mark

[icon.svg](icon.svg) is the app mark: a letter and a bolt on a blue tile. Run
`python tools/app_icon.py` to export every size on Windows, or
`node tools/icons.mjs --app` on macOS and Linux.

The same command writes the window, taskbar and package icons, the 256 × 256
[emblem](emblem.png) that the app draws on its welcome and setup screens, and the
small mark in the browser return page. On macOS and Linux add `--check` to verify
the exports. Only these compiled assets are needed at runtime.
