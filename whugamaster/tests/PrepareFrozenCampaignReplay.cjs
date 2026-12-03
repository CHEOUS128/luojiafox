'use strict';

// Copies verified runtime artifacts and rewrites only their protocol paths.
// No child process, compilation, benchmark, worker, or controller is executed.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const {createHash} = require('node:crypto');

const DEPENDENCIES = ['game-tracking.json', 'planner-standard3.yaml', 'hit-calibration.json', 'opencv_world4120.dll'];
const sha = bytes => createHash('sha256').update(bytes).digest('hex');
const fileSha = file => sha(fs.readFileSync(file));
const normalizedSha = (value, label) => {
  assert.equal(typeof value, 'string', `${label}: missing SHA256`);
  assert.match(value, /^[a-fA-F0-9]{64}$/, `${label}: invalid SHA256`);
  return value.toLowerCase();
};
function within(parent, child) {
  const relative = path.relative(parent, child);
  return relative === '' || (!path.isAbsolute(relative) && relative !== '..' && !relative.startsWith('..' + path.sep));
}
function potentialRealPath(file) {
  let current = path.resolve(file);
  const tail = [];
  while (!fs.existsSync(current)) {
    const parent = path.dirname(current);
    assert.notEqual(parent, current, `No existing parent for ${file}`);
    tail.unshift(path.basename(current));
    current = parent;
  }
  return path.join(fs.realpathSync(current), ...tail);
}
function sourceFile(root, relative) {
  const parts = relative.split(/[\\/]/);
  assert.ok(parts.length > 0 && parts.every(x => x && x !== '.' && x !== '..' && !x.includes(':') && !x.includes('\0')), `Unsafe source path: ${relative}`);
  const file = fs.realpathSync(path.join(root, ...parts));
  assert.ok(within(root, file), `Source escaped campaign directory: ${relative}`);
  assert.ok(fs.statSync(file).isFile(), `Not a regular file: ${relative}`);
  return file;
}
function originalPathInfo(value) {
  assert.equal(typeof value, 'string', 'Missing original runtime path');
  // Original Windows paths can be inspected when preparing on another OS.
  const windows = path.win32.isAbsolute(value) && !value.startsWith('/');
  const api = windows ? path.win32 : path.posix;
  assert.ok(api.isAbsolute(value), `Manifest path is not absolute: ${value}`);
  const normalized = api.normalize(value);
  const root = api.parse(normalized).root;
  const parts = normalized.slice(root.length).split(/[\\/]/);
  assert.ok(parts.length && parts.every(x => x && x !== '.' && x !== '..' && !x.includes('\0')), `Unsafe original path: ${value}`);
  return {parts, root, windows, group: (windows ? 'windows:' : 'posix:') + (windows ? root.toLowerCase() : root)};
}
function controllerLayout(originals, destination) {
  const infos = originals.map(originalPathInfo);
  const groups = new Map();
  infos.forEach((info, index) => {
    if (!groups.has(info.group)) groups.set(info.group, []);
    groups.get(info.group).push(index);
  });
  const mapped = [];
  for (const [group, indexes] of groups) {
    // Preserve relative imports between listed files, while trimming a shared
    // old machine prefix. Do not rewrite JavaScript or invent missing modules.
    let common = infos[indexes[0]].parts.slice(0, -1);
    for (const index of indexes.slice(1)) {
      const current = infos[index].parts.slice(0, -1);
      let n = 0;
      while (n < common.length && n < current.length &&
        (infos[index].windows ? common[n].toLowerCase() === current[n].toLowerCase() : common[n] === current[n])) n++;
      common = common.slice(0, n);
    }
    const base = groups.size === 1 ? destination : path.join(destination, 'volume-' + sha(group).slice(0, 12));
    for (const index of indexes) mapped[index] = path.join(base, ...infos[index].parts.slice(common.length));
  }
  return mapped;
}
function withoutRuntimePaths(protocol) {
  const copy = JSON.parse(JSON.stringify(protocol));
  delete copy.name;
  delete copy.worker;
  copy.variants = copy.variants.map(variant => {
    const v = {...variant};
    delete v.worker;
    delete v.controllerFile;
    delete v.controllerSources;
    return v;
  });
  return copy;
}

function prepareFrozenCampaignReplay(originalDirectory, newDirectory) {
  const original = fs.realpathSync(path.resolve(originalDirectory));
  assert.ok(fs.statSync(original).isDirectory(), 'Original campaign must be a directory');
  const output = potentialRealPath(newDirectory);
  assert.ok(!within(original, output) && !within(output, original), 'New directory must not overlap the original campaign');
  function requireEmptyOutput() {
    if (!fs.existsSync(output)) return;
    assert.ok(fs.lstatSync(output).isDirectory() && !fs.lstatSync(output).isSymbolicLink(), 'New directory must be a regular directory');
    assert.equal(fs.readdirSync(output).length, 0, 'New directory must be empty; existing work is never overwritten');
  }
  requireEmptyOutput();
  const manifestFile = sourceFile(original, 'manifest.json');
  const protocolFile = sourceFile(original, 'protocol.json');
  const manifestBytes = fs.readFileSync(manifestFile), protocolBytes = fs.readFileSync(protocolFile);
  const manifest = JSON.parse(manifestBytes.toString('utf8').replace(/^\uFEFF/, ''));
  const protocol = JSON.parse(protocolBytes.toString('utf8').replace(/^\uFEFF/, ''));
  assert.equal(manifest.schema, 'whuga-campaign-manifest-v3', 'Only a V3 artifact manifest is supported');
  assert.equal(sha(protocolBytes), normalizedSha(manifest.protocolSha256, 'manifest.protocolSha256'), 'Original protocol does not match frozen manifest');
  assert.ok(Array.isArray(protocol.variants) && protocol.variants.length > 0, 'Missing protocol variants');
  assert.ok(Array.isArray(manifest.variants) && manifest.variants.length === protocol.variants.length, 'Variant count mismatch');
  assert.equal(typeof protocol.name, 'string');
  assert.ok(protocol.name.length > 0, 'Protocol name must not be empty');
  assert.equal(new Set(protocol.variants.map(v => v.name)).size, protocol.variants.length, 'Duplicate variant names');
  const replay = JSON.parse(JSON.stringify(protocol));
  replay.name = protocol.name + '-replay';
  // Materialize every worker default as an explicit per-variant frozen path.
  delete replay.worker;
  const copies = new Map();
  const mappings = [];
  function queueArtifact(record, key, destination, expectedHash) {
    const item = record.artifacts?.[key];
    assert.ok(item && typeof item.path === 'string', `${record.name}: missing frozen artifact ${key}`);
    const hash = normalizedSha(item.sha256, `${record.name}/${key}`);
    if (expectedHash !== undefined) assert.equal(hash, normalizedSha(expectedHash, `${record.name}/${key} recorded hash`), `${key}: artifact/manifest hash mismatch`);
    const parts = item.path.split(/[\\/]/);
    assert.ok(parts.length === 3 && parts[0] === 'artifacts' && parts[1].toLowerCase() === hash, `Unexpected artifact layout: ${item.path}`);
    const source = sourceFile(original, item.path);
    assert.equal(fileSha(source), hash, `Frozen artifact content mismatch: ${item.path}`);
    assert.ok(within(output, destination), 'Destination escaped new directory');
    const entry = {source, destination, sha256:hash, artifact:key, variant:record.name};
    const destinationKey = process.platform === 'win32' ? destination.toLowerCase() : destination;
    const prior = copies.get(destinationKey);
    if (prior) assert.equal(prior.sha256, hash, `Two different artifacts map to ${destination}`);
    else copies.set(destinationKey, entry);
    return destination;
  }
  replay.variants = protocol.variants.map((variant, index) => {
    const record = manifest.variants[index];
    assert.equal(record.name, variant.name, 'Variant order/name mismatch');
    assert.match(record.name, /^[a-z0-9][a-z0-9-]*$/, 'Unsafe variant name');
    assert.deepEqual(record.options, variant.options, 'Worker options changed between protocol and manifest');
    assert.deepEqual(record.controllerOptions ?? {}, variant.controllerOptions ?? {}, 'Controller options changed between protocol and manifest');
    const sources = record.controllerSources ?? [];
    assert.ok(Array.isArray(sources) && sources.every(x => typeof x === 'string'), 'Invalid controllerSources');
    assert.equal(sources.length, (variant.controllerSources ?? []).length, 'Controller source count mismatch');
    const keys = ['worker', 'controller', ...DEPENDENCIES, ...sources.map((_, i) => 'controller-dependency-' + i)];
    assert.deepEqual(Object.keys(record.artifacts ?? {}).sort(), keys.slice().sort(), 'Unrecognized or incomplete artifact set; do not silently omit dependencies');
    const runtime = path.join(output, 'runtime', String(index + 1).padStart(2, '0') + '-' + record.name);
    const workerName = record.artifacts.worker.path.split(/[\\/]/).at(-1);
    const worker = queueArtifact(record, 'worker', path.join(runtime, 'worker', workerName), record.workerSha256);
    for (const name of DEPENDENCIES) queueArtifact(record, name, path.join(path.dirname(worker), name), record.dependencyHashes?.[name]);
    const controllerDestinations = controllerLayout([record.controllerFile, ...sources], path.join(runtime, 'controller'));
    const controllerFile = queueArtifact(record, 'controller', controllerDestinations[0], record.controllerSha256);
    const controllerSources = sources.map((_, i) => queueArtifact(record, 'controller-dependency-' + i, controllerDestinations[i + 1]));
    mappings.push({variant:record.name, worker:{original:record.worker, prepared:worker},
      controller:{original:record.controllerFile, prepared:controllerFile},
      controllerSources:sources.map((file, i) => ({original:file, prepared:controllerSources[i]}))});
    return {...variant, worker, controllerFile, controllerSources};
  });
  assert.deepEqual(withoutRuntimePaths(replay), withoutRuntimePaths(protocol), 'Replay changed non-path protocol parameters');
  // All input checks finish before creating any output. Failures during I/O
  // retain the partial new directory for inspection; nothing is deleted.
  requireEmptyOutput();
  fs.mkdirSync(output, {recursive:true});
  assert.equal(fs.readdirSync(output).length, 0, 'New directory became nonempty during preparation');
  const provenance = path.join(output, 'provenance');
  fs.mkdirSync(provenance);
  const backups = [
    ['manifest.json', manifestFile, manifestBytes],
    ['protocol.json', protocolFile, protocolBytes],
  ];
  for (const [name, originalFile, bytes] of backups) {
    assert.equal(fileSha(originalFile), sha(bytes), `Original ${name} changed during preparation`);
    const destination = path.join(provenance, name);
    fs.writeFileSync(destination, bytes, {flag:'wx'});
    assert.equal(fileSha(destination), sha(bytes), `Provenance ${name} copy mismatch`);
  }
  for (const entry of copies.values()) {
    assert.equal(fileSha(entry.source), entry.sha256, 'Source changed before copy: ' + entry.source);
    fs.mkdirSync(path.dirname(entry.destination), {recursive:true});
    fs.copyFileSync(entry.source, entry.destination, fs.constants.COPYFILE_EXCL);
    assert.equal(fileSha(entry.destination), entry.sha256, 'Destination SHA mismatch: ' + entry.destination);
    assert.equal(fileSha(entry.source), entry.sha256, 'Source changed during copy: ' + entry.source);
  }
  const replayBytes = Buffer.from(JSON.stringify(replay, null, 2) + '\n');
  const newProtocol = path.join(output, 'protocol.json');
  fs.writeFileSync(newProtocol, replayBytes, {flag:'wx'});
  assert.equal(fileSha(newProtocol), sha(replayBytes), 'Prepared protocol write mismatch');
  const result = {
    schema:'whuga-frozen-campaign-replay-preparation-v1', preparedAt:new Date().toISOString(),
    originalCampaign:original, preparedDirectory:output,
    originalManifestSha256:sha(manifestBytes), originalProtocolSha256:sha(protocolBytes), preparedProtocolSha256:sha(replayBytes),
    preservedNonPathParameters:true, variants:mappings, copies:[...copies.values()],
    newProjectileEmissions:0, executedWorkers:0, compiledPrograms:0,
    limitations:[
      'Preparation only: the worker/controller and four declared dependencies were copied and hash checked, never executed.',
      'The same repository benchmark/game sources are still required. Verify an old round report.sourceHashes against its sources archive and the chosen checkout.',
      'controllerSources preserve listed relative layout. Unlisted modules and hard-coded absolute imports are not invented or rewritten.',
      'External compiler toolchain, Node runtime, complete operating system and all transitive OS DLLs are not frozen by this tool.',
      'Run any future campaign into another empty results directory; the preparation directory already contains protocol.json.',
    ],
  };
  fs.writeFileSync(path.join(output, 'preparation.json'), JSON.stringify(result, null, 2) + '\n', {flag:'wx'});
  return result;
}

module.exports = {prepareFrozenCampaignReplay};
if (require.main === module) {
  try {
    assert.equal(process.argv.length, 4, 'Usage: node tests/PrepareFrozenCampaignReplay.cjs <original-campaign-directory> <new-empty-preparation-directory>');
    const result = prepareFrozenCampaignReplay(process.argv[2], process.argv[3]);
    console.log(JSON.stringify({preparedDirectory:result.preparedDirectory, variants:result.variants.length,
      copiedFiles:result.copies.length, protocol:path.join(result.preparedDirectory, 'protocol.json'), newProjectileEmissions:0}));
  } catch (error) {
    console.error(error.stack || error.message);
    process.exitCode = 1;
  }
}
