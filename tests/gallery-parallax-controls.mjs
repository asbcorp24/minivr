import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const gallery=readFileSync(new URL('../public/admin/gallery.php',import.meta.url),'utf8');
const generator=readFileSync(new URL('../public/assets/depth-generator.js',import.meta.url),'utf8');

for(const name of ['parallaxEnabled','parallaxStrength','parallaxMode','parallaxGroups','parallaxNonlinear','parallaxNonlinearStrength','rotation','rotationSpeed','hideSeamDuringRotation']){
 assert.ok(gallery.includes('name="'+name+'"'), 'Gallery must expose '+name);
}
assert.ok(gallery.includes('SELECT id,title,description,image,preview,published,projection,stereo,effects FROM panoramas'),
 'Gallery must load per-panorama effect settings');
assert.ok(gallery.includes('UPDATE panoramas SET title=?, description=?, effects=? WHERE id=?'),
 'Gallery must persist effect settings without replacing unrelated effects');
assert.ok(gallery.includes('data-depth-panel')&&gallery.includes('data-depth-generate'),
 'Gallery must provide the depth generation panel');
assert.ok(gallery.includes('/assets/depth-generator.js?v=auto-gallery-1'),
 'Gallery must reuse the existing depth estimation workflow');
assert.ok(gallery.includes("depthPanel.dataset.image=item.image"),
 'Depth generator source must follow carousel selection');
assert.ok(gallery.includes("item.projection==='360'&&item.stereo==='mono'"),
 'Parallax controls must be limited to mono 360 panoramas');
assert.ok(generator.includes("minivr:depth-saved"),
 'Depth generator must notify gallery when a map is uploaded');
assert.ok(generator.includes('saved.hidden=false'),
 'Saved depth preview must become visible after generation');
console.log('Gallery parallax controls regression tests passed');

assert.ok(gallery.includes("gallery-auto-depth-start")&&gallery.includes("gallery-auto-depth-stop"));
assert.ok(gallery.includes("if(result.needsDepth)")&&gallery.includes("await window.miniVrDepthGenerator.generate"));

assert.ok(gallery.includes("'tourDuration'=>[0,3600]"),
 'Bulk gallery settings must validate panorama duration from 0 to 3600 seconds');
assert.ok(gallery.includes("name=\"apply[<?=$key?>]\"")&&gallery.includes("tourDuration"),
 'Bulk gallery form must expose an independently selectable duration setting');
assert.ok(gallery.includes('Время показа панорамы, секунд (0 — без автоперехода)'),
 'Bulk duration must explain that zero disables automatic advance');
assert.ok(gallery.includes('В экскурсиях это время показа сцены по умолчанию')&&gallery.includes('для неё не задано собственное время'),
 'Bulk duration must be documented as the default tour-scene duration');

assert.ok(generator.includes("modelPromise")&&generator.includes("expected_image"));
