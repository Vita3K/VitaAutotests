The compiled shaders of [libvita2d](https://github.com/xerpi/libvita2d), under its MIT license, as Vita3K's `tools/native-tool` also carries them. The build embeds them in the test app, see `CMakeLists.txt`, and `render.c` draws with them.

- `clear_v`, `clear_f`: `aPosition` to the position, and the color `uClearColor`.
- `color_v`, `color_f`: `aPosition` times `wvp`, and the color `aColor`.
- `texture_v`, `texture_f`: `aPosition` times `wvp`, and `aTexcoord` to sample `tex`.
- `discard_f`: `color_f` with a first phase that kills every fragment, for the color vertex program. `tools/make_discard_f.py` builds it from `color_f.gxp`.
- `value_v`, `value_f`: `color_v` and `color_f` with the color in a texture coordinate, which isn't limited to 0 to 1. `tools/make_value_shaders.py` builds them.
