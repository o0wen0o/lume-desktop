import test from 'node:test';
import assert from 'node:assert/strict';
import {validHostMessage} from '../bridge.js';
import {initialMusicState, normalizeMusicState as normalizeRuntimeState, applyMusicTimeline} from '../music-runtime-state.js';
import {normalizeMusicState as normalizeViewState} from '../music.js';

const bins = () => Array(32).fill(0.25);
const tick = (changes = {}) => ({version:1, type:'music-timeline', session:7, revision:12, status:'playing', playing:true,
  timeline:{position:42, duration:180}, analysis:{energy:0.5, bins:bins()}, ...changes});
const track = id => ({id, title:id, artist:'Artist', album:'Album', artwork:'', duration:180, vipRequired:false});

test('the bridge accepts exactly the native music-timeline fields', () => {
  assert.equal(validHostMessage(tick()), true);
  assert.equal(validHostMessage(tick({status:'paused', playing:false, analysis:{energy:0, bins:Array(32).fill(0)}})), true);
  const {analysis, ...withoutAnalysis} = tick();
  for (const message of [
    withoutAnalysis,
    tick({queue:[track('one')]}),
    tick({current:track('one')}),
    tick({pageOpen:true}),
    tick({version:2}),
    tick({session:1.5}),
    tick({revision:-1}),
    tick({status:'stopped'}),
    tick({playing:'true'}),
    tick({timeline:{position:-1, duration:180}}),
    tick({timeline:{position:1, duration:180, extra:0}}),
    tick({analysis:{energy:2, bins:bins()}}),
    tick({analysis:{energy:0.5, bins:Array(31).fill(0)}}),
    tick({analysis:{energy:0.5, bins:[...Array(31).fill(0), 1.5]}}),
  ]) assert.equal(validHostMessage(message), false, JSON.stringify(message).slice(0, 120));
});

test('a timeline tick updates playback and keeps the queue, current track and lyrics', () => {
  const lyrics = [{startTime:0, endTime:1, fullText:'line', words:[], translation:''}];
  const state = {...normalizeRuntimeState({version:1, type:'music-state', session:7, revision:11, status:'paused',
    playing:false, current:track('one'), queue:[track('one'), track('two')], timeline:{position:10, duration:180}},
  initialMusicState()), lyrics, score:{trackId:'one'}};
  const next = applyMusicTimeline(state, tick());
  assert.deepEqual([next.revision, next.status, next.playing, next.timeline, next.analysis.energy],
    [12, 'playing', true, {position:42, duration:180}, 0.5]);
  assert.equal(next.queue, state.queue);
  assert.equal(next.current, state.current);
  assert.equal(next.lyrics, lyrics);
  assert.equal(next.score, state.score);
  assert.equal(next.type, state.type, 'the tick does not relabel the stored state');
  assert.deepEqual(applyMusicTimeline(state, tick({timeline:{position:400, duration:180}})).timeline,
    {position:180, duration:180}, 'position is clamped like a full state');
  assert.equal(applyMusicTimeline(state, tick({session:8})), state, 'a tick from another session is ignored');
});

test('the view normalizes an unchanged queue array once', () => {
  const queue = [track('one'), track('two')];
  const first = normalizeViewState({queue, current:queue[0]});
  const second = normalizeViewState({queue, current:queue[0], timeline:{position:5, duration:180}}, first);
  assert.equal(second.queue, first.queue, 'a tick keeps the normalized queue identity');
  const replaced = normalizeViewState({queue:[...queue, track('three')]}, second);
  assert.notEqual(replaced.queue, second.queue);
  assert.equal(replaced.queue.length, 3, 'a new queue array is normalized again');
});
