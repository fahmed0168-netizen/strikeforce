# Third party components

STRIKEFORCE links the following libraries. All are permissively licensed and are
distributed as source inside this repository.

| Component | Version | Licence | Use |
| --- | --- | --- | --- |
| GLFW | 3.4 | zlib/libpng | Window creation, OpenGL context, input |
| GLM | 1.0.1 | MIT (or the GLM licence) | Vector and matrix maths |
| glad | generated for GL 3.3 core | MIT / Khronos header licence | OpenGL entry point loading |
| stb_image, stb_image_write | current master | Public domain / MIT | Texture loading, screenshot writing |
| miniaudio | 0.11.x (single header, in `third_party/miniaudio`) | Public domain (or MIT No Attribution) | Audio device, mixing, WAV decoding |
| DejaVu Sans Bold | 2.37 | Bitstream Vera + Arev licence (free to use and redistribute) | HUD font atlas in `Assets/Textures/hud-font.png` |

Build tooling (not distributed with the game): llvm-mingw, CMake.

All game code, shaders, textures, geometry, names, interface and content in this project
are original work created for STRIKEFORCE. Nothing is copied from Counter-Strike 2 or any
other commercial game.
