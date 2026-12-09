#include "core.hpp"
#include "db.hpp"
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <thread>
#include <vector>
using namespace scheduler;
using namespace std::chrono_literals;
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> stopping{false};
void stop(int){ stopping.store(true,std::memory_order_relaxed); }
std::string env(const char* name,const char* fallback){const char* v=std::getenv(name);return v?v:fallback;}
struct Job { std::string id,type,csv; int attempt,max_attempts,fail_until,sleep_ms; };
void log(DB& db,const Job& j,const std::string& event,const std::string& detail="") {
    db.query("INSERT INTO execution_logs(job_id,attempt,event,detail) VALUES($1,$2,$3,$4)",{j.id,std::to_string(j.attempt),event,detail});
}
void recover(DB& db) {
    db.query(R"SQL(WITH expired AS (
        SELECT id FROM jobs WHERE status='running' AND lease_until <= now() LIMIT 100 FOR UPDATE SKIP LOCKED
    ), recovered AS (
        UPDATE jobs j SET status=CASE WHEN attempts<max_attempts THEN 'retrying' ELSE 'failed' END,
        error_code='LEASE_EXPIRED', lease_until=NULL, available_at=now(), updated_at=now()
        FROM expired e WHERE j.id=e.id RETURNING j.id,j.attempts,j.status
    ) INSERT INTO execution_logs(job_id,attempt,event,detail)
      SELECT id,attempts,status,'LEASE_EXPIRED' FROM recovered)SQL");
}
std::optional<Job> claim(DB& db) {
    Transaction tx(db);
    auto r=db.query(R"SQL(WITH next AS (
        SELECT id FROM jobs WHERE status IN ('queued','retrying') AND available_at<=now() AND attempts<max_attempts
        ORDER BY priority DESC,available_at,id LIMIT 1 FOR UPDATE SKIP LOCKED
    ) UPDATE jobs j SET status='running', attempts=attempts+1, lease_until=now()+interval '90 seconds',updated_at=now(),error_code=NULL
    FROM next WHERE j.id=next.id RETURNING j.id,j.type,j.attempts,j.max_attempts,
    coalesce(j.payload->>'csv',''),coalesce(j.payload->>'fail_until','0'),coalesce(j.payload->>'sleep_ms','0'))SQL");
    if(PQntuples(r.get())==0){tx.commit();return std::nullopt;}
    Job j{col(r,0,0),col(r,0,1),col(r,0,4),std::stoi(col(r,0,2)),std::stoi(col(r,0,3)),std::stoi(col(r,0,5)),std::stoi(col(r,0,6))};
    log(db,j,"running","Worker claimed job");tx.commit();return j;
}
bool still_owned(DB& db,const Job& j) {
    auto r=db.query("SELECT id FROM jobs WHERE id=$1 AND attempts=$2 AND status='running' AND lease_until>clock_timestamp() FOR UPDATE",{j.id,std::to_string(j.attempt)});
    return PQntuples(r.get())==1;
}
void succeed(DB& db,const Job& j,const std::vector<Customer>& customers) {
    Transaction tx(db);
    if(!still_owned(db,j)) {tx.commit();return;}
    // CSV rows, result and completion event are committed atomically. No external side effects.
    for(size_t i=0;i<customers.size();++i) db.query("INSERT INTO customers(job_id,row_number,name,email) VALUES($1,$2,$3,$4)",{j.id,std::to_string(i+1),customers[i].name,customers[i].email});
    db.query("UPDATE jobs SET status='succeeded', result=jsonb_build_object('records_imported',$2::int),lease_until=NULL,updated_at=now() WHERE id=$1",{j.id,std::to_string(customers.size())});
    log(db,j,"succeeded",j.type=="csv_import"?"CSV records committed":"Demo job completed");tx.commit();
}
void fail(DB& db,const Job& j,const JobError& e) {
    Transaction tx(db);
    if(!still_owned(db,j)){tx.commit();return;}
    bool retry=e.retryable && j.attempt<j.max_attempts;
    std::string status=retry?"retrying":"failed";
    db.query("UPDATE jobs SET status=$2,error_code=$3,lease_until=NULL,available_at=now()+($4::int*interval '1 second'),updated_at=now() WHERE id=$1",{j.id,status,e.code,std::to_string(retry?retry_delay(j.attempt):0)});
    log(db,j,status,e.code);tx.commit();
}
void process(DB& db,const Job& j) {
    try {
        std::vector<Customer> customers;
        if(j.type=="csv_import") customers=parse_csv(j.csv);
        else if(j.type=="demo") {
            std::this_thread::sleep_for(std::chrono::milliseconds(std::clamp(j.sleep_ms,0,15000)));
            if(j.attempt<=j.fail_until) throw JobError("DEMO_TRANSIENT",true);
        } else throw JobError("UNKNOWN_JOB_TYPE",false);
        succeed(db,j,customers);
    } catch(const JobError& e) {fail(db,j,e);}
}
void worker_loop(const std::string& dsn) {
    while(!stopping) {
        try {
            DB db(dsn);
            db.query("SET statement_timeout = '15s'");
            while(!stopping) {
                recover(db);
                auto job=claim(db);
                if(job) process(db,*job); else std::this_thread::sleep_for(300ms);
            }
        } catch(const std::exception&) {
            // No raw SQL error text or customer records in stdout. Expired jobs are recovered.
            std::cerr<<"Worker database operation failed; reconnecting\n";
            std::this_thread::sleep_for(1s);
        }
    }
}
int main(){
    std::signal(SIGINT,stop);std::signal(SIGTERM,stop);
    try {
        auto dsn=env("DATABASE_URL",""); if(dsn.empty()) throw std::runtime_error("DATABASE_URL is required");
        int count=std::clamp(std::stoi(env("WORKER_THREADS","4")),1,32);
        std::cout<<"Starting "<<count<<" C++ workers\n";
        std::vector<std::jthread> threads; for(int i=0;i<count;++i) threads.emplace_back(worker_loop,dsn);
        for(auto& t:threads)t.join();
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
