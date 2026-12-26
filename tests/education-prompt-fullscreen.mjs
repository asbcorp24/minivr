import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const page = readFileSync(new URL('../public/admin/education.php', import.meta.url), 'utf8');
const script = page.match(/<script>\s*([\s\S]*?)<\/script>/);
assert.ok(script, 'education admin page must contain its interaction script');
new vm.Script(script[1], { filename: 'education.php inline script' });

assert.match(page, /const promptField=form\.querySelector\('\[name="prompt"\]'\)\?\.closest\('\.edu-field'\)/, 'the existing prompt field should be reused');
assert.match(page, /movePromptIntoEditor\(\)/, 'the task prompt must move into the fullscreen editor');
assert.match(page, /restorePromptToForm\(\)/, 'the task prompt must return to its original form position on exit');
assert.match(page, /grid-template-rows:auto auto minmax\(0,1fr\) auto/, 'fullscreen layout must reserve a row for the prompt above the panorama');
assert.match(page, /edu-prompt-fullscreen input/, 'the prompt must remain editable and readable in fullscreen');
assert.match(page, /pointsInput\.value=points\.length\?JSON\.stringify\(points\):''/, 'polygon coordinates must keep using the existing form field');
console.log('Education fullscreen prompt visibility checks passed');
