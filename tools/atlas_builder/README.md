# Atlas builder

A console program that puts the pictures of the user interface together in one texture. It reads the `.png` files of
`src/resources/images/atlas` and writes two files, which are committed with the pictures:

- `src/resources/images/texture.png`: the texture. Don't edit it, the next build of the atlas replaces it.
- `src/resources/texture_atlas.h`: the position of each picture in the texture.

## Use

The target isn't part of the normal build. Run it after changing, adding or removing a picture, then build BadZX:

```
cmake --build build/x64-release --target texture_atlas
```

## Pictures

- `atlas/icons/*.png`: one file per icon. `tape.png` is `ATLAS_ICON_TAPE` (x, y, width, height).
- `atlas/*.png`: the two fonts and the keyboard. `keyboard.png` is `ATLAS_KEYBOARD_X`, `_Y`, `_WIDTH` and `_HEIGHT`.

The names can only have lowercase letters, digits and `_`. The tool chooses the positions, so they may all change when a
picture is added.

To add an icon:

1. Save it as `atlas/icons/<name>.png` (most of them are 20 x 20, white on a transparent background).
2. Build the `texture_atlas` target.
3. Add its `UI_TEXT_ICON_<NAME>` to `src/ui/ui_text.h`, with a free code.
4. Put `{ ATLAS_ICON_<NAME>, -2, 2, 20 }` in the line of that code of `glyphs_icons`, in `src/ui/ui_text.c`. The last three
   numbers are the x offset, the y offset and the advance.

The glyph tables of the fonts in `ui_text.c` have the coordinates inside `font_normal.png` and `font_small.png`, as
exported by snowb.org.
