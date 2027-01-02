# Atlas builder

A console program that puts the pictures of the user interface together in one texture, and makes the same texture at double size for
the UI scales other than 100 %. It reads the `.png` files of `src/resources/images/atlas` and the fonts of `src/resources/fonts`, and writes four
files, which are committed with them. Don't edit them, the next build of the atlas replaces them:

- `src/resources/images/texture.png`: the texture.
- `src/resources/texture_atlas.h`: the position of each picture in the texture.
- `src/resources/images/texture_2x.png`: the texture at double size. It has the pictures of
  `src/resources/images/atlas_2x`, with twice their coordinates. The fonts are drawn from the `.ttf` files, under them. The fixed width one,
  `CascadiaMono-Regular.ttf`, is also drawn under the pictures of `texture.png`.
- `src/resources/texture_fonts_2x.h`: the position and the offsets of each glyph in the texture at double size, and of the fixed width font in both.

## Use

The target isn't part of the normal build. Run it after changing, adding or removing a picture, then build BadZX:

```
cmake --build build/x64-release --target texture_atlas
```

## Pictures

- `atlas/icons/*.png`: one file per icon. `tape.png` is `ATLAS_ICON_TAPE` (x, y, width, height).
- `atlas/*.png`: the two fonts and the keyboard. `keyboard.png` is `ATLAS_KEYBOARD_X`, `_Y`, `_WIDTH` and `_HEIGHT`.

The same pictures at exactly double size, with the same names, are in `atlas_2x` (all but the fonts). One that isn't there is enlarged, so a new icon
also works without it, but looks soft.

The names can only have lowercase letters, digits and `_`. The tool chooses the positions, so they may all change when a
picture is added.

To add an icon:

1. Save it as `atlas/icons/<name>.png` (most of them are 20 x 20, white on a transparent background).
2. Save it also at 40 x 40 as `atlas_2x/icons/<name>.png`.
3. Build the `texture_atlas` target.
4. Add its `UI_TEXT_ICON_<NAME>` to `src/ui/widgets/ui_text.h`, with a free code.
5. Put `{ ATLAS_ICON_<NAME>, -2, 2, 20 }` in the line of that code of `UI_text_glyphs_icons`, in
   `src/ui/widgets/ui_text_glyphs.c`. The last three numbers are the x offset, the y offset and the advance.

The glyph tables of the fonts in `ui_text_glyphs.c` have the coordinates inside `font_normal.png` and `font_small.png`, as
exported by snowb.org. Their advances are also used with the fonts at double size, so the UI has the same layout at every scale.
