# Emocon UI Governance & Verification Spec

Every UI change—on `main` (GTK4) and on `rune` (Rune GPU host)—must satisfy these hard invariants before committing.

## 1. Geometry & Layout Invariants
- **Default panel size:** `360×400` px. No tab, sub-menu, settings card, or pop-up sheet may expand the window width past `360px` or height past `400px`.
- **Scrollbar gutter:** Every scrollable container using the overlay thin scrollbar **must** reserve at least `14px` of trailing margin (`margin-end`) so the thumb never overlaps text, pills, or keycap badges.
- **No font-glyph icons for geometric controls:** Arrows (`←`), close (`×`), chevrons (`‹`/`›`), and gears **must** be drawn as vector paths centered on `(w/2, h/2)` rather than Unicode text glyphs (whose font baselines shift vertically).

## 2. Visual & Palette Invariants
- **Active indicator:** Bold logo-crimson (`#C81E32`) text/icon (or user-selected accent), no blue underline bars.
- **Selection highlight:** Neutral background (`rgba(255,255,255,0.06)` dark / `rgba(0,0,0,0.05)` light) with darkened accent border (`#8F1524` for crimson) so emoji colors remain undistorted.
- **Dark & Light parity:** Every new widget class must define both dark and `window.emocon-root.light` rules.

## 3. Keyboard & Interaction Invariants
- Opens with search bar focused and item `0` selected.
- `Ctrl+Arrows` moves spatially across mixed-span recents and sections; `nav_cells` is rebuilt from live DOM order on every view or recents refresh.
- `Ctrl+Shift+Left/Right` switches sub-menus and selects the first cell in the target section.
- `Enter` / `Shift+Enter` inserts the selected cell; `Esc` unwinds sheet → settings → search text → search focus → hide.

## 4. Mandatory Pre-Commit Verification Gate
1. `make test` (`blood check` + `blood test`, including 3,944-emoji Pango 0-tofu check).
2. `make test-ui` (`./emocon-blood --verify-ui` in Xvfb, 100% Blood): asserts `<= 360×400` across Emoji, Kaomoji, Symbols, Snippets, Sub-menu switch, Settings, and Shortcuts view, plus pixel-level centering (`<= 1.5px`) of the Settings Back arrow and `SIGUSR1` hide/re-show.
3. **Visual screenshot review:** Inspect screenshots of every modified view before declaring done.
4. **Rune port parity rule:** The `rune` branch cannot merge to `main` until it passes the same `--verify-ui` geometry, centering, keyboard, and screenshot parity checks against this spec.
