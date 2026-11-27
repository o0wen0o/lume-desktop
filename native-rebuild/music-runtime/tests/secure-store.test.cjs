'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const { createStore } = require('../secure-store.cjs');

// A plaintext stand-in for DPAPI, so this runs without the runtime's dependencies.
test('store skips sealing and writing when the saved plaintext would not change', () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'lume-store-'));
    let sealed = 0;
    const safeStorage = { encryptString: text => { sealed++; return Buffer.from(text); }, decryptString: value => value.toString() };
    try {
        const store = createStore(root, safeStorage);
        store.set('providerStorage', { 'online_provider:kugou:cookie': 'kg_mid=1' });
        assert.equal(sealed, 1);
        store.set('providerStorage', { 'online_provider:kugou:cookie': 'kg_mid=1' });
        store.delete('missing');
        assert.equal(sealed, 1);
        store.set('providerStorage', { 'online_provider:kugou:cookie': 'kg_mid=2' });
        assert.equal(sealed, 2);
        const restored = createStore(root, safeStorage);
        restored.set('providerStorage', { 'online_provider:kugou:cookie': 'kg_mid=2' });
        assert.equal(sealed, 2);
        assert.equal(restored.get('providerStorage')['online_provider:kugou:cookie'], 'kg_mid=2');
        restored.delete('providerStorage');
        assert.equal(sealed, 3);
        assert.equal(createStore(root, safeStorage).get('providerStorage', null), null);
    } finally { fs.rmSync(root, { recursive: true, force: true }); }
});

test('store writes an unchanged value again when the file was removed from outside', () => {
    const root = fs.mkdtempSync(path.join(os.tmpdir(), 'lume-store-'));
    let sealed = 0;
    const safeStorage = { encryptString: text => { sealed++; return Buffer.from(text); }, decryptString: value => value.toString() };
    const file = path.join(root, 'folia-accounts.dpapi');
    try {
        const store = createStore(root, safeStorage);
        store.set('providerStorage', { 'online_provider:kugou:cookie': 'kg_mid=1' });
        fs.unlinkSync(file);
        store.set('providerStorage', { 'online_provider:kugou:cookie': 'kg_mid=1' });
        assert.equal(sealed, 2);
        assert.ok(fs.existsSync(file));
        assert.equal(createStore(root, safeStorage).get('providerStorage')['online_provider:kugou:cookie'], 'kg_mid=1');
    } finally { fs.rmSync(root, { recursive: true, force: true }); }
});
