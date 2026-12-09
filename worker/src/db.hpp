#pragma once
#include <libpq-fe.h>
#include <memory>
#include <string>
#include <vector>
#include <stdexcept>
namespace scheduler {
using Result=std::unique_ptr<PGresult,decltype(&PQclear)>;
class DB {
    std::unique_ptr<PGconn,decltype(&PQfinish)> conn_;
public:
    explicit DB(const std::string& dsn):conn_(PQconnectdb(dsn.c_str()),PQfinish) {
        if(!conn_ || PQstatus(conn_.get())!=CONNECTION_OK) throw std::runtime_error("database connection failed");
    }
    Result query(const char* sql,const std::vector<std::string>& args={}) {
        std::vector<const char*> values; for(auto& a:args) values.push_back(a.c_str());
        Result r(PQexecParams(conn_.get(),sql,static_cast<int>(values.size()),nullptr,values.data(),nullptr,nullptr,0),PQclear);
        if(!r || (PQresultStatus(r.get())!=PGRES_TUPLES_OK && PQresultStatus(r.get())!=PGRES_COMMAND_OK)) throw std::runtime_error("database query failed");
        return r;
    }
    void rollback() noexcept { try {query("ROLLBACK");} catch(...) {} }
};
inline std::string col(const Result& r,int row,int c) { return PQgetvalue(r.get(),row,c); }
class Transaction {
    DB& db; bool done=false;
public:
    explicit Transaction(DB& d):db(d){db.query("BEGIN");}
    void commit(){db.query("COMMIT");done=true;}
    ~Transaction(){if(!done)db.rollback();}
};
}
