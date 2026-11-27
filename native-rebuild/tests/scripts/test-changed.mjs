#!/usr/bin/env node
// Runs only the ctest tests whose inputs changed since each one last passed.
//
// A test's fingerprint covers its ctest definition (command and properties),
// the executable and file arguments it runs, and every runtime artifact its
// executable depends on in the Ninja graph: helper exes, DLLs, and the staged
// UI through generated/ui_integrity_manifest.h. Executables and DLLs are hashed
// with their link timestamps zeroed, so a relink that produces the same code
// keeps the old fingerprint. A test runs when its fingerprint differs from the
// one recorded at its last pass; failed, skipped and never-run tests always run.
//
// Always run, whatever their fingerprint: tests whose command lives outside
// the build tree and tests labeled source-scan, which read the source tree at
// runtime where no build output reflects it. A test that reads another build
// output at runtime must reach it through add_dependencies, or it is missed.
//
// Usage, from native-rebuild/ after building (--build builds first; that and
// any test run need the MSVC x64 environment only for the build):
//   node tests/scripts/test-changed.mjs [--preset windows-release] [--build]
//        [--full] [--list] [--explain <test>] [--forget] [-- <extra ctest arguments>]
//   --full     run every test, still recording passes
//   --list     print what would run and why, run nothing
//   --explain  print the files in one test's fingerprint, run nothing
//   --forget   drop the recorded passes, so the next run is a full one

import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const STATE_VERSION = 1;
const ALWAYS_LABEL = 'source-scan';
// Compile and link intermediates: their bytes change on every rebuild, and the
// executable that consumes them already reflects any real change.
const INTERMEDIATE = new Set(['.obj', '.o', '.lib', '.a', '.res', '.pdb', '.exp', '.ilk', '.idb', '.rsp', '.d']);

const sourceRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const repoRoot = path.dirname(sourceRoot);

function parseArgs(argv) {
  const options = { preset: 'windows-release', build: false, full: false, list: false, forget: false, explain: null,
    ctestArgs: [] };
  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    if (arg === '--') { options.ctestArgs = argv.slice(i + 1); break; }
    if (arg === '--preset') options.preset = argv[++i];
    else if (arg === '--explain') options.explain = argv[++i];
    else if (arg === '--build') options.build = true;
    else if (arg === '--full') options.full = true;
    else if (arg === '--list') options.list = true;
    else if (arg === '--forget') options.forget = true;
    else throw new Error(`unknown argument ${arg}; pass ctest arguments after --`);
  }
  if (!options.preset) throw new Error('--preset needs a name');
  return options;
}

function normalize(p) {
  return path.resolve(p).replace(/\\/g, '/').toLowerCase();
}

function binaryDirFor(preset) {
  const presets = JSON.parse(fs.readFileSync(path.join(sourceRoot, 'CMakePresets.json'), 'utf8'));
  const test = (presets.testPresets || []).find((p) => p.name === preset);
  const configureName = test ? test.configurePreset : preset;
  const configure = (presets.configurePresets || []).find((p) => p.name === configureName);
  if (!configure || !configure.binaryDir) throw new Error(`no configure preset with a binaryDir for ${preset}`);
  const dir = configure.binaryDir.replace(/\$\{sourceDir\}/g, sourceRoot).replace(/\$\{presetName\}/g, configureName);
  return path.resolve(dir);
}

function cmakeTool(buildDir, name) {
  try {
    const cache = fs.readFileSync(path.join(buildDir, 'CMakeCache.txt'), 'utf8');
    const match = /^CMAKE_COMMAND:INTERNAL=(.+)$/m.exec(cache);
    if (match) {
      const candidate = path.join(path.dirname(match[1].trim()), `${name}.exe`);
      if (fs.existsSync(candidate)) return candidate;
    }
  } catch { /* fall back to PATH */ }
  return name;
}

function run(command, args, options) {
  const result = spawnSync(command, args, { stdio: 'inherit', ...options });
  if (result.error) throw result.error;
  return result.status ?? 1;
}

function listTests(ctest, buildDir) {
  const result = spawnSync(ctest, ['--test-dir', buildDir, '--show-only=json-v1'],
    { encoding: 'utf8', maxBuffer: 256 * 1024 * 1024 });
  if (result.error) throw result.error;
  if (result.status !== 0) throw new Error(`ctest --show-only failed:\n${result.stderr}`);
  return JSON.parse(result.stdout).tests.map((test) => {
    const properties = {};
    for (const p of test.properties || []) properties[p.name] = p.value;
    return { name: test.name, command: test.command || [], properties };
  });
}

// Ninja build statements as output -> inputs (explicit, implicit and order-only).
function parseNinja(buildDir) {
  const text = fs.readFileSync(path.join(buildDir, 'build.ninja'), 'utf8').replace(/\$\r?\n[ \t]*/g, '');
  const graph = new Map();
  const variables = new Map();
  const unescape = (value) => value.replace(/\$([$: ])/g, '$1');
  for (const line of text.split(/\r?\n/)) {
    const assignment = /^([A-Za-z0-9_.-]+) = (.*)$/.exec(line);
    if (assignment) { variables.set(assignment[1], unescape(assignment[2])); continue; }
    if (!line.startsWith('build ')) continue;
    const outputs = [];
    const inputs = [];
    let token = '';
    let seenColon = false;
    let ruleSkipped = false;
    const flush = () => {
      if (!token) return;
      if (!seenColon) outputs.push(token);
      else if (!ruleSkipped) ruleSkipped = true;
      else if (token !== '|' && token !== '||' && token !== '|@') inputs.push(token);
      token = '';
    };
    for (let i = 6; i < line.length; i++) {
      const c = line[i];
      if (c === '$' && line[i + 1] === '{') {
        const end = line.indexOf('}', i);
        if (end > i) { token += variables.get(line.slice(i + 2, end)) ?? ''; i = end; continue; }
      }
      if (c === '$' && i + 1 < line.length) { token += line[++i]; continue; }
      if (c === ' ') { flush(); continue; }
      if (c === ':' && !seenColon) { flush(); seenColon = true; continue; }
      token += c;
    }
    flush();
    const resolved = inputs.map((p) => normalize(path.resolve(buildDir, p)));
    for (const out of outputs) {
      if (out === '|') continue;
      graph.set(normalize(path.resolve(buildDir, out)), resolved);
    }
  }
  return graph;
}

function runtimeArtifacts(graph, root, buildDir) {
  const prefix = normalize(buildDir) + '/';
  const seen = new Set([root]);
  const stack = [root];
  const artifacts = [];
  while (stack.length) {
    for (const input of graph.get(stack.pop()) || []) {
      if (seen.has(input)) continue;
      seen.add(input);
      stack.push(input);
      if (!input.startsWith(prefix) || input.includes('/cmakefiles/')) continue;
      if (INTERMEDIATE.has(path.extname(input))) continue;
      artifacts.push(input);
    }
  }
  return artifacts;
}

// Zero the fields a relink rewrites even when the code is identical: the COFF
// and export timestamps, the checksum, debug-directory timestamps and the
// CodeView PDB signature.
function normalizePe(source) {
  const b = Buffer.from(source);
  const u16 = (o) => (o + 2 <= b.length ? b.readUInt16LE(o) : -1);
  const u32 = (o) => (o + 4 <= b.length ? b.readUInt32LE(o) : -1);
  const zero = (o, n) => { if (o >= 0 && o + n <= b.length) b.fill(0, o, o + n); };
  if (u16(0) !== 0x5a4d) return b;
  const pe = u32(0x3c);
  if (pe < 0 || u32(pe) !== 0x4550) return b;
  const coff = pe + 4;
  const sections = u16(coff + 2);
  const optionalSize = u16(coff + 16);
  const optional = coff + 20;
  const plus = u16(optional) === 0x20b;
  zero(coff + 4, 4);
  zero(optional + 64, 4);
  const directoryCount = u32(optional + (plus ? 108 : 92));
  const directories = optional + (plus ? 112 : 96);
  const sectionTable = optional + optionalSize;
  const offsetOf = (rva) => {
    for (let i = 0; i < sections; i++) {
      const s = sectionTable + i * 40;
      const va = u32(s + 12);
      const size = Math.max(u32(s + 8), u32(s + 16));
      if (rva >= va && rva < va + size) return rva - va + u32(s + 20);
    }
    return -1;
  };
  if (directoryCount > 0) {
    const exportRva = u32(directories);
    if (exportRva > 0) zero(offsetOf(exportRva) + 4, 4);
  }
  if (directoryCount > 6) {
    const debugRva = u32(directories + 48);
    const debugSize = u32(directories + 52);
    const start = debugRva > 0 ? offsetOf(debugRva) : -1;
    for (let e = start; start >= 0 && e + 28 <= start + debugSize && e + 28 <= b.length; e += 28) {
      zero(e + 4, 4);
      const pointer = u32(e + 24);
      if (u32(e + 12) === 2 && u32(pointer) === 0x53445352) zero(pointer + 4, 20);
    }
  }
  return b;
}

class Digests {
  constructor(previous) { this.previous = previous || {}; this.current = {}; }

  file(abs) {
    const key = normalize(abs);
    const stat = fs.statSync(abs);
    const cached = this.previous[key] || this.current[key];
    if (cached && cached[0] === stat.mtimeMs && cached[1] === stat.size) {
      this.current[key] = cached;
      return cached[2];
    }
    let bytes = fs.readFileSync(abs);
    if (/\.(exe|dll)$/i.test(abs)) bytes = normalizePe(bytes);
    const digest = createHash('sha1').update(bytes).digest('hex');
    this.current[key] = [stat.mtimeMs, stat.size, digest];
    return digest;
  }

  directory(abs) {
    const hash = createHash('sha1');
    const walk = (dir) => {
      for (const entry of fs.readdirSync(dir, { withFileTypes: true }).sort((a, b) => (a.name < b.name ? -1 : 1))) {
        const full = path.join(dir, entry.name);
        if (entry.isDirectory()) walk(full);
        else if (entry.isFile()) hash.update(`${path.relative(abs, full)}\0${this.file(full)}\n`);
      }
    };
    walk(abs);
    return hash.digest('hex');
  }
}

function fingerprint(test, graph, buildDir, digests) {
  const buildPrefix = normalize(buildDir) + '/';
  const files = {};
  const add = (abs, digest) => { files[path.relative(repoRoot, abs).replace(/\\/g, '/')] = digest; };
  const [program, ...args] = test.command;
  const stat = (p) => { try { return fs.statSync(p); } catch { return null; } };
  const programStat = program ? stat(program) : null;
  if (programStat?.isFile()) add(program, digests.file(program));
  for (const arg of args) {
    if (!path.isAbsolute(arg)) continue;
    const s = stat(arg);
    if (s?.isFile()) add(arg, digests.file(arg));
    // Directories in the build tree are the tests' scratch space; only
    // source-tree directories are inputs.
    else if (s?.isDirectory() && !normalize(arg).startsWith(normalize(path.join(repoRoot, 'build-artifacts')) + '/')) {
      add(arg, digests.directory(arg));
    }
  }
  if (program) {
    for (const artifact of runtimeArtifacts(graph, normalize(program), buildDir)) {
      if (stat(artifact)?.isFile()) add(artifact, digests.file(artifact));
    }
  }
  const definition = JSON.stringify({ command: test.command, properties: test.properties });
  const always = !program || !normalize(program).startsWith(buildPrefix) ||
    (test.properties.LABELS || []).includes(ALWAYS_LABEL);
  const sorted = Object.keys(files).sort();
  const hash = createHash('sha1').update(definition);
  for (const key of sorted) hash.update(`\0${key}\0${files[key]}`);
  return { definition: createHash('sha1').update(definition).digest('hex'), files, fp: hash.digest('hex'), always,
    missing: !programStat };
}

function reasonFor(print, last) {
  if (print.always) return 'always runs (source-scan or command outside the build tree)';
  if (print.missing) return 'executable missing';
  if (!last) return 'no recorded pass';
  if (last.definition !== print.definition) return 'ctest definition changed';
  const changed = Object.keys(print.files).filter((f) => last.files[f] !== print.files[f]);
  const dropped = Object.keys(last.files).filter((f) => !(f in print.files));
  const all = [...changed, ...dropped];
  return all.length ? `changed: ${all.slice(0, 3).join(', ')}${all.length > 3 ? ` (+${all.length - 3})` : ''}` : 'changed';
}

function readCosts(buildDir) {
  const costs = {};
  try {
    const text = fs.readFileSync(path.join(buildDir, 'Testing', 'Temporary', 'CTestCostData.txt'), 'utf8');
    for (const line of text.split(/\r?\n/)) {
      if (line === '---') break;
      const [name, , cost] = line.split(' ');
      if (cost !== undefined) costs[name] = Number(cost);
    }
  } catch { /* no history yet */ }
  return costs;
}

// name -> true when the test ran and passed; skipped and not-run tests count as
// not passed, since they proved nothing.
function junitResults(junitPath) {
  const results = new Map();
  let xml;
  try { xml = fs.readFileSync(junitPath, 'utf8'); } catch { return null; }
  const decode = (s) => s.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&apos;/g, "'").replace(/&amp;/g, '&');
  const testcase = /<testcase\b([^>]*?)(\/>|>([\s\S]*?)<\/testcase>)/g;
  for (let m; (m = testcase.exec(xml));) {
    const name = /\bname="([^"]*)"/.exec(m[1]);
    if (!name) continue;
    const status = /\bstatus="([^"]*)"/.exec(m[1]);
    const body = m[3] || '';
    results.set(decode(name[1]), Boolean(status && status[1] === 'run' && !/<(failure|error|skipped)\b/.test(body)));
  }
  return results;
}

function main() {
  const options = parseArgs(process.argv.slice(2));
  const buildDir = binaryDirFor(options.preset);
  const statePath = path.join(buildDir, 'Testing', 'test-changed-state.json');
  if (options.forget) {
    fs.rmSync(statePath, { force: true });
    console.log(`test-changed: forgot recorded passes (${statePath})`);
    return 0;
  }
  if (options.build) {
    const status = run(cmakeTool(buildDir, 'cmake'), ['--build', '--preset', options.preset], { cwd: sourceRoot });
    if (status !== 0) return status;
  }
  if (!fs.existsSync(path.join(buildDir, 'build.ninja'))) throw new Error(`${buildDir} is not configured; run cmake --preset ${options.preset}`);

  let state = { version: STATE_VERSION, passed: {}, digests: {} };
  try {
    const loaded = JSON.parse(fs.readFileSync(statePath, 'utf8'));
    if (loaded.version === STATE_VERSION) state = loaded;
  } catch { /* first run */ }

  const ctest = cmakeTool(buildDir, 'ctest');
  const tests = listTests(ctest, buildDir).filter((t) => !t.properties.DISABLED);
  const graph = parseNinja(buildDir);
  const digests = new Digests(state.digests);
  const costs = readCosts(buildDir);
  const selected = [];
  const prints = {};
  let skippedSeconds = 0;
  for (const test of tests) {
    const print = fingerprint(test, graph, buildDir, digests);
    prints[test.name] = print;
    const last = state.passed[test.name];
    if (options.full || print.always || print.missing || !last || last.fp !== print.fp) {
      selected.push({ name: test.name, reason: options.full ? 'full run' : reasonFor(print, last) });
    } else {
      skippedSeconds += costs[test.name] || 0;
    }
  }

  if (options.explain) {
    const print = prints[options.explain];
    if (!print) throw new Error(`no enabled test named ${options.explain}`);
    const last = state.passed[options.explain];
    console.log(`${options.explain}: ${last && last.fp === print.fp && !print.always ? 'unchanged' : reasonFor(print, last)}`);
    for (const [file, digest] of Object.entries(print.files).sort()) console.log(`  ${digest.slice(0, 12)}  ${file}`);
    return 0;
  }
  console.log(`test-changed: ${selected.length} of ${tests.length} tests to run, ` +
    `${tests.length - selected.length} unchanged since their last pass (~${Math.round(skippedSeconds)}s skipped)`);
  if (options.list) {
    for (const { name, reason } of selected) console.log(`  ${name}: ${reason}`);
    return 0;
  }
  // Keep fresh digests even when nothing runs, so the next run hashes less.
  const save = () => {
    state.digests = digests.current;
    fs.mkdirSync(path.dirname(statePath), { recursive: true });
    fs.writeFileSync(`${statePath}.tmp`, JSON.stringify(state));
    fs.renameSync(`${statePath}.tmp`, statePath);
  };
  if (!selected.length) { save(); return 0; }

  const temporary = path.join(buildDir, 'Testing', 'Temporary');
  fs.mkdirSync(temporary, { recursive: true });
  const listPath = path.join(temporary, 'test-changed-selection.txt');
  const junitPath = path.join(temporary, 'test-changed-junit.xml');
  fs.writeFileSync(listPath, selected.map((t) => t.name).join('\n') + '\n');
  fs.rmSync(junitPath, { force: true });
  const status = run(ctest, ['--preset', options.preset, '--tests-from-file', listPath, '--output-junit', junitPath,
    ...options.ctestArgs], { cwd: sourceRoot });

  const results = junitResults(junitPath);
  if (!results) {
    console.warn('test-changed: no JUnit report; recorded nothing');
  } else {
    for (const [name, passed] of results) {
      const print = prints[name];
      if (passed && print) state.passed[name] = { fp: print.fp, definition: print.definition, files: print.files };
      else delete state.passed[name];
    }
  }
  save();
  return status;
}

try {
  process.exitCode = main();
} catch (error) {
  console.error(`test-changed: ${error.message}`);
  process.exitCode = 1;
}
