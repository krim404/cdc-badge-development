# Canvas view (plugin-drawn) & widgets

The canvas is the one view the **plugin draws itself**: you own all rendering, the
host owns input for any focused widget. Use it when no host view (`ui-views.md`)
fits. Source of truth: `vendor/cdc-badge-plugins/sdk/cdc-badge-plugin/src/canvas.rs`
(module `canvas`, no capability required). Working layout: `examples/sci_calc`.

Every canvas call returns `Result` (draw calls `Result<()>`): use `?` in a
function that returns `Result`, or `log::if_err` in an export. The snippets
below leave the result out for brevity. Outside the foreground plugin of an
unlocked badge `push` returns `Err(Busy)` and the other calls `Err(NotFound)`.

**Read the E-Paper discipline in `pitfalls.md` first**: 296×128, ~100-300 ms per
partial refresh, ghosting. Redraw only when a shown value changes - never per tick.

**View lifecycle is YOUR job**: pop every view you push once it is no longer
needed (`ui::pop()` / `ui::pop_to_plugin()`); views left on the stack survive
plugin exit and trap the user. For animations NEVER push a new canvas per frame
- push ONE canvas in `plugin_on_enter` and reuse it for every frame. Per-frame
updates go through canvas elements (below) or, second choice, `clear()` +
redraw + `commit(false)` on the same view.

## Lifecycle of a canvas

```rust
canvas::push(title, key_action_id, widget_action_id);  // title "" = no header bar
let (w, h) = canvas::body_size()?;                      // drawable area in px (below header)
canvas::set_footer(hint);                               // footer hint text
canvas::clear();                                        // queue-erase body to white
// ... draw calls (queued) ...
canvas::commit(full_refresh: bool);                     // flush: true = full, false = partial
```

Draw calls are queued and only appear on `commit`. Push the canvas once (in
`plugin_on_enter`), then redraw the whole face into the body when something changes.

## Fonts & text

```rust
canvas::set_font(font_id: u8) -> Result<()>;            // persists until clear / next set_font
canvas::set_text_size(size: u8);                        // 1..3 multiplier
canvas::set_text_inverted(inverted: bool);              // true = white text (over black)
canvas::draw_text(x: i16, y: i16, text);
canvas::draw_text_aligned(x: i16, y: i16, w: i16, text, align: u8);  // ALIGN_LEFT/CENTER/RIGHT
canvas::pick_font_that_fits(text, max_width_px: i16, candidates: &[u8]) -> Result<u8>;
```

Font ids (codepage matters for non-ASCII):

| Const | Font | Charset |
|-------|------|---------|
| `FONT_BUILTIN` (0) | Adafruit-GFX 6x8 | CP437 (has umlauts) |
| `FONT_BOLD_9PT` (1) | FreeMonoBold 9pt | Latin-1 |
| `FONT_BOLD_12PT` (2) | FreeMonoBold 12pt | Latin-1 |
| `FONT_BOLD_18PT` (3) | FreeMonoBold 18pt | ASCII only |
| `FONT_BOLD_24PT` (4) | FreeMonoBold 24pt | ASCII only |

`pick_font_that_fits` measures **width only** (pure measurement, no state change);
pass candidates largest-to-smallest, the last is the fallback. It does NOT check the
128 px height - cap the size and keep your own y-offsets inside `body_size().1`.

**Symbols:** to draw a CP437 pictograph (♥ ↑ ░ ...) pass its Unicode character to
`draw_text`; the host maps UTF-8 to CP437. The full glyph set and the two
exceptions (`0x0A` / `0x0D`) are in `ui-views.md` (Icons & symbols).

## Shapes

```rust
canvas::draw_rect(x, y, w, h, filled: bool);   // filled = solid black, else outline
canvas::hline(x, y, w);                         // horizontal line (dividers)
canvas::vline(x, y, h);                         // vertical line
canvas::draw_icon(x, y, icon_id: u16);          // built-in 16x16 icon (ids: ui-views.md)
```

All coordinates are `i16`, relative to the canvas body top-left.

## Elements (animation without redrawing)

Draw calls can be grouped into named **elements** that are moved, hidden or
removed afterwards - the host replays the retained display list with the
element's offset applied, so a frame update is two calls instead of a full
redraw. This is the base of every movement on the canvas: the plugin moves an
element itself as below, or hands it to a tween (`graphics.md`).

```rust
canvas::elem_begin(elem_id: u32) -> Result<()>;  // start tagging draw calls (creates elem)
canvas::elem_end();                              // stop tagging (back to static background)
canvas::elem_set_offset(elem_id, ox: i16, oy: i16) -> Result<()>;  // absolute offset
canvas::elem_move(elem_id, dx: i16, dy: i16) -> Result<()>;        // relative shift
canvas::elem_show(elem_id, visible: bool) -> Result<()>;           // hide keeps it recorded
canvas::elem_remove(elem_id) -> Result<()>;      // drop elem + its draws, space reclaimed
```

Contract:
- Element ids are plugin-chosen, non-zero, own namespace (unrelated to widget ids).
  Max 16 elements; `clear()` drops all elements with the display list.
- Offsets are relative to the coordinates the draw calls were recorded with;
  `(0, 0)` restores the recorded position. Offsets/show/remove take effect on the
  next `commit`.
- `elem_begin` on an existing id appends more draw calls to that element.
  To change an element's content (e.g. a counter text), `elem_remove` +
  `elem_begin` + redraw it (or `elem_clear`, which keeps its offset, layer and
  tweens) - arena space is compacted, so this is cheap and safe
  to repeat.
- Display list capacity is shared with untagged draws: 96 commands, 2 KB text
  arena, 8 KB bitmap arena per canvas.

Animation pattern (from `examples/canvas_demo` page 6):

```rust
// once, when building the page:
canvas::elem_begin(ELEM_BALL)?;
canvas::draw_circle(x0, y0, 6, true);   // recorded base position
canvas::elem_end();
canvas::commit(true);

// per animation step (throttled in plugin_on_tick, e.g. every 400 ms):
canvas::elem_move(ELEM_BALL, dx, dy)?;  // or elem_set_offset for absolute
canvas::commit(false);                  // partial refresh
```

Throttle steps yourself in `plugin_on_tick` (fires every ~50 ms - do NOT step
every tick; ~2-3 steps/s is the panel's practical limit) and stop animating
when the value/scene is static.

## Frame sequences (firmware-paced flip-book)

For movement of parts of the screen use tweens and sprites (`graphics.md`). For a
short fixed animation (a pulse, a padlock, a loading figure) hand the
firmware a set of 1-bpp frames and let it play them; it owns the pacing and the
refreshes. The sequence keeps its total time: a panel slower than the frame
time skips overdue frames, the final frame always shows.

```rust
canvas::frame_bytes(width: u16, height: u16) -> usize;      // bytes of one frame (rows byte-padded)
canvas::frames_set(width: u16, height: u16, bitmaps: &[u8]) -> Result<u32>;  // frames back to back, returns count
canvas::frames_play(first: u32, length: u32, backward: bool, frame_ms: u32,
                    x: i16, y: i16, final_refresh: canvas::FinalRefresh) -> Result<()>;
canvas::frames_skip() -> Result<()>;     // jump to the final frame, fires FRAMES_DONE (NotFound if none runs)
canvas::frames_stop() -> Result<()>;     // stop without final frame or event
canvas::frames_state() -> Option<u32>;   // frame shown now, None when nothing plays
```

Contract:
- At most `FRAMES_MAX_COUNT` (16) frames, each at most `body_size()`; the host
  keeps a copy until the next `frames_set` or until the canvas is popped.
  `frames_set` returns `Err(Busy)` while a sequence plays.
- `frame_ms` is `FRAMES_MIN_FRAME_MS` (200) to `FRAMES_MAX_FRAME_MS` (60000);
  `FRAMES_DEFAULT_FRAME_MS` (800) is about one partial refresh.
- A frame replaces its whole box at body-local `(x, y)`. After the last frame
  the canvas content shows again as the final frame (`FinalRefresh::Partial`,
  `Full` or `Settle`), so draw and commit the resting picture before playing.
- Any key and any view or modal covering the canvas skip to the final frame
  (the key still reaches the plugin). Subscribe to `event::FRAMES_DONE` to
  learn the end: `user_data` 1 = skipped, 0 = played out; it reaches the
  foreground plugin only. Toasts wait while a sequence plays.

Pattern (from `examples/canvas_demo` page 11, which replays on every
`FRAMES_DONE` with `user_data == 0`):

```rust
canvas::draw_bitmap(x, y, W, H, &rest)?;   // the final frame
canvas::commit(false)?;
canvas::frames_set(W, H, &frames)?;
canvas::frames_play(1, 3, false, canvas::FRAMES_DEFAULT_FRAME_MS, x, y,
                    canvas::FinalRefresh::Partial)?;
```

## Canvas widgets (host-driven input)

Optional inline widgets the host focuses and drives, so you do not parse keystrokes
for sliders/text yourself:

```rust
canvas::add_slider(widget_id, min, max, initial, step);  // 6 and 2 increase, 4 and 8 decrease
canvas::add_text(widget_id, max_len: u16, initial: Option<&str>);  // T9 text field
canvas::add_button(widget_id);                           // Y on focus = committed
canvas::remove_widget(widget_id);
canvas::set_value(widget_id, value);  canvas::get_value(widget_id) -> Result<i32>;
canvas::set_text(widget_id, text);    canvas::get_text(widget_id, max_len) -> Result<String>;
canvas::set_focus(widget_id);         canvas::get_focus() -> Result<u32>;   // 0 = none (keys go to plugin)
canvas::set_key_repeat(initial_ms, repeat_ms);   // held-key auto-repeat
canvas::set_long_press_action(action_id);        // 0 disables; see below
```

## Event flow (`plugin_on_action`)

The canvas fires two separate actions, set in `push(title, key_action_id, widget_action_id)`:

| Event | `action_id` | `idx` | `user_data` |
|-------|-------------|-------|-------------|
| key press (not consumed by focused widget) | `key_action_id` | focused widget id | **key ASCII code** |
| widget changed / committed / cancelled | `widget_action_id` | `widget_id` | `WIDGET_CHANGED` (1) / `WIDGET_COMMITTED` (2) / `WIDGET_CANCELLED` (3) |
| long press (if `set_long_press_action`) | the long-press action | 0 | key ASCII code |

So read the pressed key from **`user_data`**, never `idx` (the #1 canvas mistake,
see `pitfalls.md`). With no focused widget, every key reaches `key_action_id`.
With `key_action_id` 0 the canvas has no key action: `N` closes it and the other
keys do nothing.

**Back-key footgun & key conventions:** the canvas key callback receives *every* key
while the canvas is foreground, so you must follow the keypad conventions yourself
(`ui-views.md`): `N` = back (call `ui::pop()`, or the user is trapped), `Y` = select,
`2`/`8` = scroll, `4`/`6` = left/right, `3` = menu. Long-press `N` force-quits the
plugin (firmware-handled - you never see it).

Registering `set_long_press_action` opts the canvas into deferred input: a tap fires
the key callback on **release**, a hold fires the long-press action and suppresses the tap.
