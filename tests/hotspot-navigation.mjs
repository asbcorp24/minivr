import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
const helperSource = readFileSync(new URL('../public/assets/hotspot-navigation.js', import.meta.url), 'utf8');
const helperUrl = 'data:text/javascript;base64,' + Buffer.from(helperSource).toString('base64');
const { resolveSceneHotspotTarget } = await import(helperUrl);

const scenes = [
  { id: 41, panorama_id: 82 },
  { id: 42, panorama_id: 83 },
];
assert.deepEqual(
  resolveSceneHotspotTarget({ type: 'scene', target_scene_id: 42, target_panorama_id: 83 }, scenes),
  { sceneId: 42, panoramaId: 83 },
);
assert.deepEqual(
  resolveSceneHotspotTarget({ type: 'scene', target_scene_id: 42 }, scenes),
  { sceneId: 42, panoramaId: 83 },
  'the tour scene payload is sufficient when the SQL panorama alias is absent',
);
assert.equal(resolveSceneHotspotTarget({ type: 'info', target_scene_id: 42 }, scenes), null);
assert.equal(resolveSceneHotspotTarget({ type: 'scene', target_scene_id: 999 }, scenes), null);
assert.equal(resolveSceneHotspotTarget({ type: 'scene', target_scene_id: 0 }, scenes), null);

const viewer = readFileSync(new URL('../public/assets/viewer.js', import.meta.url), 'utf8');
assert.match(viewer, /CircleGeometry\(20,64\)/, 'the clickable area must cover the portal caption');
assert.match(viewer, /renderer\.domElement\.addEventListener\('click'/, 'portal activation must handle standard click/tap events');
assert.match(viewer, /resolveSceneHotspotTarget\(h,tourData\.scenes\)/, 'portal target should fall back to the loaded tour scene');
console.log('Portal hit-area and navigation tests passed');
