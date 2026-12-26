import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';

const viewer = readFileSync(new URL('../public/assets/viewer.js', import.meta.url), 'utf8');
assert.match(viewer, /effectSettings\.parallaxMicroMotion!==true&&!boosted/, 'hybrid foliage motion must be opt-in');
assert.match(viewer, /effectSettings\.parallaxMicroMotion===true\|\|new URLSearchParams\(location\.search\)\.get\('micro_motion_preview'\)==='1'/, 'hybrid mask creation must be opt-in except explicit preview');
assert.match(viewer, /enabled:\(settings\.parallaxMicroMotion===true\|\|query\.get\('micro_motion_preview'\)==='1'\)/, 'tiled foliage motion must be opt-in except explicit preview');

const bulk = readFileSync(new URL('../public/admin/panorama-bulk-upload.php', import.meta.url), 'utf8');
assert.match(bulk, /json_encode\(\['parallaxMicroMotion'=>false\]/, 'new bulk uploads must store an explicit disabled setting');

const archive = readFileSync(new URL('../src/tour-archive.php', import.meta.url), 'utf8');
assert.match(archive, /\$fx\['parallaxMicroMotion'\]=\(\$fx\['parallaxMicroMotion'\]\?\?false\)===true/, 'legacy archives without the option must import it as disabled');
console.log('Vegetation micro-motion defaults are off');
