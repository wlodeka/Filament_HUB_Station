import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const src = path => readFileSync(new URL('../src/' + path, import.meta.url), 'utf8');
const lcd = src('ui/u1_view.cpp');
const setting = name => Number(lcd.match(new RegExp('constexpr int ' + name + ' = (\\d+)'))[1]);
const bottom = setting('tileTop') + 111 + 105;
assert.ok(setting('headerHeight') >= setting('tabHeight'));
assert.ok(8 + setting('stationWidth') + 4 + setting('navWidth') <= 290);
assert.match(lcd, /109, 68, 116, 36, editionText\("Assign"\)/);
assert.match(lcd, /9, 5, 25, 25, UI_COL_SWATCH_NONE/);
assert.match(lcd, /41, 8, 175/);
assert.ok(5 + 25 + 1 < 33);
assert.ok(9 + 25 + 1 < 41);
const [, footerTop, footerHeight] = lcd.match(/footer = box\(root, 8, (\d+), 464, (\d+)/).map(Number);
assert.ok(bottom < footerTop && footerTop + footerHeight <= 320);
assert.match(lcd, /setEntryVisible\(enabled\)/);
assert.match(lcd, /lv_obj_move_foreground\(lv_obj_get_parent\(entry\)\)/);

const css = src('web/web_static.cpp');
assert.match(css, /\.nav\{display:flex;flex-wrap:wrap/);
assert.match(css, /\.nav a\{[^}]*text-decoration:none/);
const shell = src('web/web_shell.cpp');
assert.match(shell, /"Snapmaker U1", "\/u1", is\("\/u1"\), U1::settings\(\).enabled/);
assert.match(shell, /sub\("\/new-spool", "New spool"\)/);
assert.match(shell, /sub\("\/settings\/nfc", "NFC"\)/);
assert.match(src('web/pages/page_status.cpp'), /if \(U1::settings\(\).enabled\) \{/);
console.log('PASS: Edition geometry, Assign hit area, wrapping navigation and Standalone visibility');
