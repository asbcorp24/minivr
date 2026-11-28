import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const source=readFileSync(new URL('../public/admin/gallery.php',import.meta.url),'utf8');
assert.ok(source.includes("name=\"parallaxMicroMotion\""),'Gallery must expose the foliage micro-motion checkbox');
assert.ok(source.includes("$effects['parallaxMicroMotion']=isset($_POST['parallaxMicroMotion']);"),'Gallery must save the checkbox state into panorama effects');
assert.ok(source.includes("parallaxMicroMotion:false"),'Carousel must default missing micro-motion settings to off');
assert.ok(source.includes("!empty($selectedEffects['parallaxMicroMotion'])?'checked':''"),'Gallery checkbox must reflect the selected panorama setting');
console.log('Gallery foliage micro-motion toggle checks passed');
