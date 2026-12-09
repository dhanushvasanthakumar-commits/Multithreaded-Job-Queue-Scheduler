export const MAX_CSV_BYTES=1024*1024;
export function normalizeJob(body) {
  const {type,priority=5,max_attempts=3}=body??{};
  const integer=(value,min,max,name)=>{
    if(!Number.isInteger(value)||value<min||value>max) throw new Error(`${name} must be an integer between ${min} and ${max}`);
    return value;
  };
  integer(priority,0,10,'priority');integer(max_attempts,1,5,'max_attempts');
  if(type==='demo') return {type,priority,max_attempts,payload:{sleep_ms:integer(body.sleep_ms??1000,0,15000,'sleep_ms'),fail_until:integer(body.fail_until??0,0,5,'fail_until')}};
  if(type==='csv_import') {
    if(typeof body.csv!=='string'||!body.csv.trim()||Buffer.byteLength(body.csv)>MAX_CSV_BYTES||body.csv.includes('\0')) throw new Error('CSV must be non-empty text of at most 1 MiB without NUL bytes');
    return {type,priority,max_attempts,payload:{csv:body.csv}};
  }
  throw new Error('type must be demo or csv_import');
}
export function validId(id){return typeof id==='string' && /^[1-9]\d{0,18}$/.test(id)&&BigInt(id)<=9223372036854775807n;}
