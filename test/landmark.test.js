import test from 'node:test';
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import https from 'node:https';
import { extract, fieldSpec, normalize } from '../src/landmark.js';
import { preparePayload, packReviewed } from '../src/payload.js';
import { runLandmark } from '../src/report.js';

function mock(t, respond) {
  const original = https.request;
  t.after(() => { https.request = original; });
  const calls = [];
  https.request = (url, options, callback) => {
    const req = new EventEmitter();
    req.end = data => {
      calls.push({url, options, body: JSON.parse(data)});
      const [statusCode, json, headers = {}] = respond(calls.length);
      const res = Object.assign(new EventEmitter(), { statusCode, headers });
      callback(res);
      res.emit('data', Buffer.from(JSON.stringify(json)));
      res.emit('end');
    };
    return req;
  };
  return calls;
}

function response(projects) {
  const answers = Object.fromEntries(Object.keys(fieldSpec()).map(k => [k, {status:'missing', value:null}]));
  answers.projects = {status:'bound', type:'list', ...projects};
  return {id:'example', model:'landmark-1', answers};
}

test('approved request and repeated Unicode evidence', async t => {
  const calls = mock(t, () => [200, response({value:['Ada','Ada',null,'Ada'], spans:[[2,5],[6,9],null,null], confidences:[0.1,0.8]})]);
  const payload = preparePayload([{label:'example',raw:'😀 Ada Ada'}]);
  const result = await runLandmark(payload, {key:'fixture'});
  assert.equal(calls.length, 1);
  assert.equal(calls[0].url, 'https://api.landbase.com/inference/extractions');
  assert.equal(calls[0].options.headers.Authorization, 'Bearer fixture');
  assert.equal(calls[0].options.method,'POST');
  assert.deepEqual(calls[0].body,{state:'😀 Ada Ada',model:'landmark-1',fields:fieldSpec()});
  const items = result.fields.projects.items;
  assert.equal(items.length, 1);
  assert.equal(items[0].start,6);
  assert.equal(items[0].mentions,2);
  assert.equal(items[0].evidence,'Ada');
  assert.ok(!JSON.stringify(result).includes('fixture'));
});

test('filtering same-label documents cannot expand the reviewed budget', () => {
  const preview = preparePayload(['a','b','c'].map(x => ({label:'same',raw:x.repeat(300)})),{maxChars:550});
  assert.equal(preview.docs.length,2);
  const subset = packReviewed(preview,[0]);
  assert.equal(subset.chunks[0].state,preview.docs[1].text);
  assert.ok(subset.chunks[0].state.length < 300);
  assert.equal(subset.chunks[0].parts[0].docId,0);
});

test('no ambiguous answers or invalid evidence', async t => {
  assert.deepEqual(normalize(response({status:'ambiguous',value:['A'],spans:[[0,1]]})).projects.items, []);
  mock(t, () => [200,response({value:['X','A','B'],spans:[[0,1],[0,8],[-1,1]]})]);
  const report = await runLandmark(preparePayload([{raw:'A'},{raw:'B'}]), {key:'fixture'});
  assert.deepEqual(report.fields.projects.items,[]);
});

for (const [status, detail] of [[401,'unauthorized'],[429,'model_capacity_exceeded'],[503,'backend_unavailable'],[503,'unknown'],[503,'usage_commit_unavailable'],[504,'backend_timeout']]) {
  test('no automatic retry for '+detail, async t => {
    const calls = mock(t, () => [status,{detail},{'retry-after':'0'}]);
    await assert.rejects(extract('test',{key:'fixture'}),{status});
    assert.equal(calls.length,1);
  });
}

test('retry known pre-execution failure', async t => {
  const calls = mock(t, n => n === 1 ? [503,{detail:'admission_unavailable'}] : [200,response({value:[]})]);
  await extract('test',{key:'fixture'});
  assert.equal(calls.length,2);
});

test('reject incomplete success', async t => {
  mock(t, () => [200,{answers:{}}]);
  await assert.rejects(extract('test',{key:'fixture'}), /Incomplete/);
});
