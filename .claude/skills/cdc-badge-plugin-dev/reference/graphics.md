# Graphics: movement, sprites, pictures, QR codes

Everything here draws into a canvas (`canvas.md`) and needs no capability. Sources
of truth: `vendor/cdc-badge-plugins/sdk/cdc-badge-plugin/src/{anim,sprite,surface,qr,image,canvas}.rs`.
Run `badge emulate canvas_demo` to see most of it, `badge emulate snake` for a game
and `badge emulate name_badge` for text effects.

**Let the firmware move things.** The e-paper shows at most about 5 steps a second.
A tween or a playing sprite is started once; the firmware advances it, refreshes the
panel and fires an action at the end. The plugin needs no code per step. Plan
movements of 500 ms and more.

| You want | Use |
|----------|-----|
| move, slide in, bounce, blink a part of the screen | tween (`anim`) on a canvas element |
| a figure with several pictures | `sprite`, drawn into an element |
| a long line that scrolls | `canvas::marquee` |
| a short fixed flip-book | frame sequence (`canvas.md`) |
| grey areas | `canvas::set_shade` |
| something in front of or behind something else | `canvas::elem_set_z` |
| a QR code | `qr` + `canvas::draw_bitmap` |
| a PNG or JPEG in your layout | `image` + `canvas::draw_bitmap` |
| a picture larger than the screen, a printout | `surface` |

All bitmaps have the same layout: rows padded to whole bytes, most significant bit
first, a set bit is black.

## Tweens (`anim`)

A tween moves a canvas **element** (`canvas::elem_begin`) by changing its offset.

```rust
canvas::elem_begin(ELEM_TITLE)?;
canvas::draw_text(0, 20, "Hello")?;            // the resting place is offset (0, 0)
canvas::elem_end()?;
let slide = anim::Anim::element(ELEM_TITLE)
    .from(-100, 0).to(0, 0)                    // without from(): the current offset
    .duration_ms(800)
    .ease(anim::Ease::CubicOut)
    .on_done(ACT_DONE)                         // plugin_on_action(ACT_DONE, handle, element id)
    .start()?;                                 // handle
anim::Anim::element(ELEM_LINE).to(0, 40).duration_ms(600).after(slide).start()?;   // starts afterwards
```

More builder steps: `delay_ms`, `repeat` (`anim::REPEAT_FOREVER`), `yoyo` (there and
back), `show_on_start`, `hide_when_done`. Easings: `Linear`, `QuadIn`, `QuadOut`,
`QuadInOut`, `CubicIn`, `CubicOut`, `CubicInOut`, `Overshoot`, `Bounce`, `Step`, `Elastic`.

```rust
anim::blink(elem_id: u32, period_ms: u16, count: u16, done_action_id: u32) -> Result<u32>;
anim::slide_group(elem_ids: &[u32], dx: i16, dy: i16, duration_ms: u16, ease: Ease, done_action_id: u32) -> Result<u32>;
anim::pause(handle: u32, paused: bool) -> Result<()>;
anim::cancel(handle: u32) -> Result<()>;       // 0 = all; Err(NotFound) when none runs
anim::state(handle: u32) -> Result<State>;     // Delayed | Running | Paused | Finished
anim::active_count() -> Result<u32>;
```

`canvas::set_anim_policy(canvas::ANIM_REFRESH_AUTO, max_fps)` sets the pace: 1 to 5
steps a second, 0 for the default of 4. `ANIM_REFRESH_AUTO` cleans the panel once
after the movement, `ANIM_REFRESH_LIGHT` leaves the ghosting to the plugin.

## Sprites (`sprite`)

A sprite is a sheet of 1 to 32 frames of the same size below each other. A canvas
holds up to 8. They need an open canvas and go when it is popped or cleared;
`canvas::clear_ex(canvas::CLEAR_KEEP_SPRITES)` keeps them for the next screen.

```rust
let walker = sprite::Sprite::from_sheet(16, 16, 4, &SHEET)?;     // 4 frames of 16x16
canvas::elem_begin(ELEM_WALKER)?;
canvas::draw_sprite(0, 40, walker.handle())?;                    // follows the current frame
canvas::elem_end()?;
canvas::commit(false)?;
walker.play(sprite::Mode::Loop, 250, sprite::REPEAT_FOREVER, 0)?;    // Once | Loop | PingPong
anim::Anim::element(ELEM_WALKER).to(200, 0).duration_ms(4000).start()?;   // walks across
```

Other sources: `Sprite::from_image(png_or_jpeg, target_w, frame_h)`,
`Sprite::from_surface(&surface, w, h, frame_count)`, `sprite::spinner()` for a
loading figure. Methods: `set_frame`, `frame`, `set_frame_durations`, `set_scale`,
`set_flags` (`FLAG_FLIP_H`, `FLAG_FLIP_V`, `FLAG_ROT_90`, `FLAG_OPAQUE`), `set_mask`,
`stop`, `destroy`, `stamp_onto(&surface, x, y)`. A `Sprite` may be dropped, the canvas
keeps it; `Sprite::from_handle` gets it back from a stored handle.

## Marquee, shades, layers

```rust
canvas::marquee(x: i16, y: i16, window_w: i16, text: &str, step_px: u16, frame_ms: u16) -> Result<u32>;
canvas::set_shade(shade: u8) -> Result<()>;    // SHADE_LIGHT 64, SHADE_MEDIUM 128, SHADE_DARK 192, SHADE_SOLID 255
canvas::set_ink_white(white: bool) -> Result<()>;      // draw shapes in white, to cut something out
canvas::elem_set_z(elem_id: u32, z: i8) -> Result<()>; // higher is in front, untagged draws are 0
canvas::elem_offset(elem_id: u32) -> Result<(i16, i16)>;
canvas::elem_bounds(elem_id: u32) -> Result<(i16, i16, u16, u16)>;   // x, y, w, h: for collisions
canvas::elem_clear(elem_id: u32) -> Result<()>;        // new content, keeps offset, layer and tweens
```

`set_shade` acts on the filled shapes after it: `draw_rect`, `draw_circle`,
`draw_triangle`, `draw_round_rect`. `marquee` returns the handle of its sprite:
`Sprite::from_handle(handle).stop()` ends it.

## QR codes (`qr`)

```rust
qr::measure(data: &str, max_version: u8, ecc: Ecc) -> Result<u16>;   // modules per side
qr::render_bitmap(data: &str, max_version: u8, ecc: Ecc, scale: u8, quiet_modules: u8) -> Result<QrBitmap>;
// QrBitmap { data, stride_bytes, side_px }; Ecc: Low | Medium | Quartile | High
```

```rust
const QR_MAX_VERSION: u8 = 10;
const QR_QUIET: u8 = 2;                        // white border, scanners need it
let (_w, h) = canvas::body_size()?;
let modules = qr::measure(text, QR_MAX_VERSION, qr::Ecc::Low)? + 2 * u16::from(QR_QUIET);
let scale = (h / modules).max(1) as u8;        // as large as the screen allows
let code = qr::render_bitmap(text, QR_MAX_VERSION, qr::Ecc::Low, scale, QR_QUIET)?;
let side = code.side_px as i16;
canvas::draw_bitmap(0, 0, side, side, &code.data)?;
canvas::commit(true)?;                         // a full refresh gives clean edges
```

Codes with 2 pixels per module and more scan well; keep the text short.

## Pictures (`image`)

```rust
image::info(data: &[u8]) -> Result<(u16, u16)>;               // size of a PNG or JPEG
image::render(data: &[u8], target_w: u16) -> Result<MonoImage>;   // scaled and dithered to black/white
// MonoImage { data, stride_bytes, width_px, height_px }
```

At most about 1 megapixel. Bundle a small picture with `include_bytes!`, or read it
from the plugin folder with `fs::read`. To show a picture alone use
`ui::view_image` (`ui-views.md`).

## Offscreen surfaces (`surface`)

A drawing area of any size without a screen, with the drawing calls of the canvas as
methods: at most 2 per plugin with 64 KB each, freed on drop.

```rust
let band = surface::Surface::create(384, 120)?;
band.draw_text(8, 30, "Ticket 42")?;
let raster = band.export()?;                   // Raster { data, stride_bytes, width_px, height_px }
let jpg = band.export_jpg(80)?;
```

The vendored plugin `thermo_printer` prints such a raster.
