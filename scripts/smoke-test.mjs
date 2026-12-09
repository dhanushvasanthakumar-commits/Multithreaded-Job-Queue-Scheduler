// Run against a fresh local Compose stack. Creates synthetic records and demo jobs.
import assert from 'node:assert/strict';
const base=process.env.SCHEDULER_URL??'http://localhost:8080';
async function api(path,body){const r=await fetch(base+'/api'+path,{method:body===undefined?'GET':'POST',headers:{'Content-Type':'application/json'},body:body===undefined?undefined:JSON.stringify(body),signal:AbortSignal.timeout(20000)});if(!r.ok)throw Error(`${path}: ${r.status} ${await r.text()}`);return r.json();}
async function terminal(id){for(let i=0;i<90;i++){const j=await api('/jobs/'+id);if(['succeeded','failed'].includes(j.status))return j;await new Promise(r=>setTimeout(r,500));}throw Error('Timed out waiting for '+id);}
await api('/health');
const [retry,csv,bad,fail]=await Promise.all([
 api('/jobs',{type:'demo',priority:9,sleep_ms:250,fail_until:1,max_attempts:3}),
 api('/jobs',{type:'csv_import',csv:'name,email\nAlice,alice@example.test\n"Doe, Bob",bob@example.test'}),
 api('/jobs',{type:'csv_import',csv:'wrong,email\nAlice,alice@example.test'}),
 api('/jobs',{type:'demo',sleep_ms:0,fail_until:5,max_attempts:2})]);
const [r,c,b,f]=await Promise.all([retry,csv,bad,fail].map(j=>terminal(j.id)));
assert.equal(r.status,'succeeded');assert.equal(r.attempts,2);assert(r.logs.some(l=>l.event==='retrying'));
assert.equal(c.status,'succeeded');assert.equal(c.result.records_imported,2);
assert.equal(b.status,'failed');assert.equal(b.attempts,1);assert.equal(b.error_code,'CSV_HEADER');
assert.equal(f.status,'failed');assert.equal(f.attempts,2);assert.equal(f.error_code,'DEMO_TRANSIENT');
const diagnosis=await api('/jobs/'+b.id+'/diagnose',{});assert(['rule-based','AI-assisted'].includes(diagnosis.source));assert(diagnosis.diagnosis);
console.log('Smoke test passed: success, retry, CSV import, validation failure, retry exhaustion and diagnosis.');
