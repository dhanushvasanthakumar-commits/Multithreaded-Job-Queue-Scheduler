import express from 'express';
import pg from 'pg';
import {normalizeJob,validId} from './validation.js';
import {diagnose} from './diagnostics.js';
const {Pool}=pg;
if(!process.env.DATABASE_URL)throw new Error('DATABASE_URL required');
const pool=new Pool({connectionString:process.env.DATABASE_URL,max:10,connectionTimeoutMillis:5000,statement_timeout:10000});
const app=express();app.disable('x-powered-by');app.use(express.json({limit:'8mb'}));
// Require JSON on writes to prevent simple cross-origin HTML form submissions.
app.use((req,res,next)=>req.method==='POST'&&!req.is('application/json')?res.status(415).json({error:'Use Content-Type: application/json'}):next());
const route=fn=>(req,res,next)=>Promise.resolve(fn(req,res)).catch(next);
const safeFields='id,type,priority,status,attempts,max_attempts,available_at,created_at,updated_at,result,error_code';
const idMiddleware=(req,res,next)=>validId(req.params.id)?next():res.status(400).json({error:'Invalid job id'});
app.get('/api/health',route(async(req,res)=>{await pool.query('SELECT 1');res.json({status:'ok'});}));
app.get('/api/jobs',route(async(req,res)=>{
 const result=await pool.query(`SELECT ${safeFields} FROM jobs ORDER BY id DESC LIMIT 200`);
 res.json(result.rows);
}));
app.get('/api/stats',route(async(req,res)=>{
 const r=await pool.query('SELECT status,count(*)::int AS count FROM jobs GROUP BY status');res.json(Object.fromEntries(r.rows.map(row=>[row.status,row.count])));
}));
app.post('/api/jobs',route(async(req,res)=>{
 let j;try{j=normalizeJob(req.body);}catch(e){return res.status(400).json({error:e.message});}
 const c=await pool.connect();try{
  await c.query('BEGIN');
  const r=await c.query(`INSERT INTO jobs(type,priority,payload,max_attempts) VALUES($1,$2,$3,$4) RETURNING ${safeFields}`,[j.type,j.priority,JSON.stringify(j.payload),j.max_attempts]);
  await c.query("INSERT INTO execution_logs(job_id,attempt,event,detail) VALUES($1,0,'queued','Job submitted')",[r.rows[0].id]);
  await c.query('COMMIT');res.status(202).json(r.rows[0]);
 }catch(e){await c.query('ROLLBACK').catch(()=>{});throw e;}finally{c.release();}
}));
app.get('/api/jobs/:id',idMiddleware,route(async(req,res)=>{
 const r=await pool.query(`SELECT ${safeFields} FROM jobs WHERE id=$1`,[req.params.id]);if(!r.rowCount)return res.status(404).json({error:'Job not found'});
 const logs=await pool.query('SELECT attempt,event,detail,created_at FROM execution_logs WHERE job_id=$1 ORDER BY id',[req.params.id]);
 res.json({...r.rows[0],logs:logs.rows});
}));
// AI is opt-in per click; only one outstanding request in this local demonstration.
let aiBusy=false;
app.post('/api/jobs/:id/diagnose',idMiddleware,route(async(req,res)=>{
 const r=await pool.query(`SELECT ${safeFields} FROM jobs WHERE id=$1`,[req.params.id]);if(!r.rowCount)return res.status(404).json({error:'Job not found'});
 if(!['failed','retrying'].includes(r.rows[0].status))return res.status(409).json({error:'Diagnostics are available for failed or retrying jobs'});
 if(aiBusy)return res.status(429).json({error:'A diagnostic request is already running'});
 aiBusy=true;try{res.json(await diagnose(r.rows[0]));}finally{aiBusy=false;}
}));
app.use((err,req,res,next)=>{if(res.headersSent)return next(err);if(err.type==='entity.too.large')return res.status(413).json({error:'Request too large'});if(err.type==='entity.parse.failed')return res.status(400).json({error:'Invalid JSON'});console.error('API operation failed:',err.code??'unknown');res.status(500).json({error:'Server operation failed'});});
const server=app.listen(Number(process.env.PORT??3000),process.env.HOST??'127.0.0.1',()=>console.log('Scheduler API ready'));
process.on('SIGTERM',()=>server.close(()=>pool.end().finally(()=>process.exit(0))));
