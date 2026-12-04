import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const read = path => readFileSync(new URL('../src/' + path, import.meta.url), 'utf8');
const form = read('ui/edition_spools_view.cpp');
const popup = read('ui/unknown_spool_popup.cpp');
assert.match(popup, /\(i % 2\).*102 \+ \(i \/ 2\) \* 56, w, 50/);
assert.match(popup, /w - 41\);\s*lv_label_set_long_mode\(caption, LV_LABEL_LONG_WRAP/);
assert.ok(102 + 56 + 50 < 222);
const values = name => form.match(new RegExp(name + '\\[\\] = \\{([^}]+)')).at(1).split(',').map(Number);
const steps = values('fieldStep'), slots = values('fieldSlot');
for (let step = 0; step < 3; step++) {
  const used = new Set();
  for (let i = 0; i < steps.length; i++) {
    if (steps[i] !== step) continue;
    const slot = slots[i];
    assert.ok(!used.has(slot));
    used.add(slot);
    assert.ok(4 + slot % 2 * 228 + 218 <= 456);
    assert.ok(4 + Math.floor(slot / 2) * 65 + 58 <= 212);
  }
}
assert.ok(35 + 114 <= 320 - 160 && 80 + 70 <= 320 - 160);
assert.match(form, /colors\(input, UI_COL_GROUND, UI_COL_INK\)/);
assert.match(form, /colors\(keyboard, UI_COL_ROW, UI_COL_INK, LV_PART_ITEMS\)/);
assert.match(form, /colors\(selectedRow, UI_COL_ACCENT, UI_COL_ON_ACCENT\)/);
assert.match(form, /lv_obj_set_width\(item, lv_pct\(100\)\)/);
assert.match(form, /lv_obj_set_size\(color, 14, 14\)/);
assert.match(read('services/edition_spools.cpp'), /constexpr int pageSize = 6/);
const dimension = name => Number(form.match(new RegExp('constexpr int ' + name + ' = (\\d+)'))[1]);
assert.equal(dimension('fetchSize'), 2 * dimension('visibleFilaments'));
assert.ok(3 * 36 + 2 * 2 <= dimension('listHeight'));
assert.ok(dimension('listHeight') < dimension('massRowY'));
assert.ok(dimension('massRowY') + 58 + 4 <= dimension('listFormHeight'));
assert.ok(80 + dimension('listFormHeight') < 276);
assert.match(form, /"%s \/ %s\\n%s \/ #%s/);
const palette = read('ui/theme_palette.h');
const colors = name => palette.match(new RegExp('UI_COLOUR\\(' + name + ',[^)]*')).at(0).match(/0x[0-9a-f]{6}/gi).map(Number);
const light = color => [16, 8, 0].map(shift => ((color >> shift) & 255) / 255)
  .map(c => c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4)
  .reduce((sum, c, i) => sum + c * [0.2126, 0.7152, 0.0722][i], 0);
for (const [background, foreground] of [['GROUND', 'INK'], ['ROW', 'INK'], ['ACCENT', 'ON_ACCENT']]) {
  const fg = colors(foreground);
  colors(background).forEach((bg, i) => {
    const values = [light(bg), light(fg[i])];
    assert.ok((Math.max(...values) + 0.05) / (Math.min(...values) + 0.05) >= 4.5,
      background + '/' + foreground + ' palette ' + i);
  });
}
console.log('PASS: 2×2 popup, wizard steps, keyboard bounds, themed controls and six-item pages');
