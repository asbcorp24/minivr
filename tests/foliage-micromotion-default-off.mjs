import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const source=readFileSync(new URL('../public/admin/panorama.php',import.meta.url),'utf8');
assert.ok(
  source.includes("!empty($savedEffects['parallaxMicroMotion'])?'checked':''"),
  'Foliage micro-motion checkbox must only be checked when explicitly enabled'
);
assert.ok(
  !source.includes("!array_key_exists('parallaxMicroMotion',$savedEffects)||!empty($savedEffects['parallaxMicroMotion'])"),
  'Missing saved setting must not enable foliage micro-motion by default'
);
console.log('Foliage micro-motion default-off check passed');
