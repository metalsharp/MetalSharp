const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const repo = path.resolve(__dirname, '..');
const winePatch = fs.readFileSync(
  path.join(repo, '..', 'tools', 'bundles', 'wine', '0001-x87sidecar-cooperative.patch'),
  'utf8',
);
const routes = fs.readFileSync(path.join(repo, 'src-c', 'runtime', 'steam_actions.c'), 'utf8');

test('Wine sidecar selection uses Wine-resolved machine metadata', () => {
  assert.match(winePatch, /loader_exec\( argv, machine, TRUE \)/);
  assert.match(winePatch, /loader_exec\( new_argv, machine, FALSE \)/);
  assert.match(winePatch, /machine == IMAGE_FILE_MACHINE_I386/);
  assert.doesNotMatch(winePatch, /get_pe_file_machine\( argv\[2\] \)/);
  assert.match(winePatch, /--cooperative/);
  assert.match(winePatch, /x87sidecar_is_regular_file/);
  assert.doesNotMatch(winePatch, /atoi\( dot \+ 1 \)/);
  assert.match(winePatch, /x87sidecar\.\%d/);
  assert.ok(winePatch.indexOf('--cooperative') < winePatch.indexOf('#ifdef HAVE_WINE_PRELOADER'));
});

test('sidecar remains scoped to the restored D3D9 route', () => {
  assert.match(routes, /pipeline_is_d3d9\(pipeline\)/);
  assert.match(routes, /ROSETTA_X87_PATH/);
});
