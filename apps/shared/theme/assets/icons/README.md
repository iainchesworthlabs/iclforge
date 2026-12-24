# Generated

The script [`assets/icon/generate_icons.py`](../../../../../assets/icon/generate_icons.py) makes the image files in this directory. Do not edit them. Change the script, and then run `python assets/icon/generate_icons.py`, which needs Pillow. The script also makes the icons and the banner for Android, and `favicon-32.png` for the WASM demo.

| File | Use |
| --- | --- |
| `iclforge.ico` | The icon of the Windows program, through `forge-gui.rc` |
| `iclforge.icns` | The icon of the macOS bundle |
| `iclforge-32.png`, `iclforge-256.png` | The window icon (`main.cpp`) and the About dialog, in the resource `forge_gui_icons`. The Linux package also installs them as `forge-gui.png` in the hicolor directories. |

A person writes `forge-gui.rc.in`. The build makes `forge-gui.rc` from it, with the path of the `.ico`.
