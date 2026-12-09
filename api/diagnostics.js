const hints={
 DEMO_TRANSIENT:'The simulated transient failure was requested by the demo configuration. Reduce the failure count or allow more attempts.',
 CSV_HEADER:'The CSV header must be name,email in that order.',
 CSV_INVALID:'Check the CSV delimiter, quote escaping and column count.',
 CSV_INVALID_ROW:'Ensure every row has a non-empty name and a structurally valid email address.',
 CSV_EMPTY:'Include at least one customer record after the header.',
 CSV_TOO_MANY_ROWS:'Split the import into batches of 5,000 records or fewer.',
 LEASE_EXPIRED:'Check worker availability, database connectivity and processing duration before resubmitting.',
 UNKNOWN_JOB_TYPE:'Check that the job type is supported by the worker.'
};
export function localDiagnosis(job){
 return {source:'rule-based',diagnosis:hints[job.error_code]??'Review the execution history and worker health.',recommendation:job.status==='retrying'?'An automatic retry is scheduled.':job.status==='failed'?'Correct the underlying problem before creating a new job.':'Review the latest job status.'};
}
// Explicitly allowlisted metadata: never send CSV payloads, names, emails, or raw logs.
export function diagnosticContext(job){return {type:job.type,status:job.status,attempts:job.attempts,max_attempts:job.max_attempts,error_code:Object.hasOwn(hints,job.error_code)?job.error_code:'UNSPECIFIED'};}
export async function diagnose(job,env=process.env,request=fetch){
 const fallback=localDiagnosis(job);
 if(!env.OPENAI_API_KEY||!env.OPENAI_MODEL)return fallback;
 try {
  const response=await request('https://api.openai.com/v1/chat/completions',{
   method:'POST',headers:{Authorization:`Bearer ${env.OPENAI_API_KEY}`,'Content-Type':'application/json'},
   body:JSON.stringify({model:env.OPENAI_MODEL,messages:[{role:'system',content:'You are a job scheduler troubleshooting assistant. Use only supplied metadata. State uncertainty. Suggest concise safe manual diagnostic steps. Never claim to have performed an action. Do not request customer data, credentials, or execute commands.'},{role:'user',content:JSON.stringify(diagnosticContext(job))}],max_completion_tokens:500}),signal:AbortSignal.timeout(15000)
  });
  if(!response.ok)throw new Error('provider error');
  const data=await response.json();const answer=data.choices?.[0]?.message?.content;
  if(typeof answer!=='string'||!answer.trim())throw new Error('empty response');
  return {source:'AI-assisted',diagnosis:answer.slice(0,4000),recommendation:'Advisory only. Review before acting; no jobs or data were modified.'};
 }catch{return {...fallback,notice:'AI unavailable; showing deterministic guidance.'};}
}
