import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const page = readFileSync(new URL('../public/admin/education.php', import.meta.url), 'utf8');
const script = page.match(/<script>\s*([\s\S]*?)<\/script>/);
assert.ok(script, 'education admin page must contain its interaction script');
new vm.Script(script[1], { filename: 'education.php inline script' });

assert.match(page, /class="edu-polygon-stage"/, 'the panorama needs a dedicated responsive stage');
assert.match(page, /id="edu-map" width="1920" height="960"/, 'the editor should render a detailed 2:1 panorama canvas');
assert.match(page, /id="edu-add-mode"[^>]*aria-pressed="true"/, 'point placement mode must be visible and enabled initially');
assert.match(page, /addEventListener\('pointerdown'/, 'point placement must support mouse, pen and touch input');
assert.match(page, /map\.clientWidth.*map\.clientHeight/, 'pointer mapping must use the canvas content box rather than its bordered outer rectangle');
assert.match(page, /r\.left-map\.clientLeft/, 'pointer mapping must compensate for the canvas left border');
assert.match(page, /r\.top-map\.clientTop/, 'pointer mapping must compensate for the canvas top border');
assert.match(page, /edu-polygon-box:fullscreen/, 'fullscreen mode must have its own layout');
assert.match(page, /edu-polygon-actions/, 'undo and clear controls must remain available in fullscreen');
assert.match(page, /pointsInput\.value=points\.length\?JSON\.stringify\(points\):''/, 'every point edit must update the form payload');
console.log('Education fullscreen polygon editor checks passed');
