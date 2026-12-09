#pragma once
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <vector>

namespace scheduler {
struct JobError : std::runtime_error {
    std::string code;
    bool retryable;
    JobError(std::string c, bool r) : std::runtime_error(c), code(std::move(c)), retryable(r) {}
};
struct Customer { std::string name, email; };
inline int retry_delay(int attempt) { return 1 << std::clamp(attempt - 1, 0, 5); }
inline std::string trim(std::string s) {
    auto space = [](unsigned char c){ return std::isspace(c); };
    s.erase(s.begin(), std::find_if_not(s.begin(),s.end(),space));
    s.erase(std::find_if_not(s.rbegin(),s.rend(),space).base(),s.end());
    return s;
}
// CSV state machine: quoted fields, doubled quotes, LF/CRLF, embedded newlines.
inline std::vector<Customer> parse_csv(std::string csv) {
    if (csv.size() > 1024*1024 || csv.find('\0') != std::string::npos) throw JobError("CSV_INVALID",false);
    if (csv.starts_with("\xEF\xBB\xBF")) csv.erase(0,3);
    enum State { start, unquoted, quoted, closed } state = start;
    std::vector<std::string> row;
    std::vector<Customer> customers;
    std::string field;
    bool header = false, active = false;
    auto finish_field = [&]{ row.push_back(std::move(field)); field.clear(); state=start; if(row.size()>2) throw JobError("CSV_INVALID",false); };
    auto finish_row = [&]{
        finish_field();
        if (row.size()!=2) throw JobError("CSV_INVALID",false);
        if (!header) {
            if (trim(row[0])!="name" || trim(row[1])!="email") throw JobError("CSV_HEADER",false);
            header=true;
        } else {
            auto name=trim(row[0]), email=trim(row[1]);
            auto at=email.find('@');
            if(name.empty() || name.size()>200 || email.size()>254 || at==std::string::npos || at==0 || at+1>=email.size() || email.find('@',at+1)!=std::string::npos || std::any_of(email.begin(),email.end(),[](unsigned char c){return std::isspace(c);})) throw JobError("CSV_INVALID_ROW",false);
            customers.push_back({std::move(name),std::move(email)});
            if(customers.size()>5000) throw JobError("CSV_TOO_MANY_ROWS",false);
        }
        row.clear(); active=false;
    };
    for(size_t i=0;i<csv.size();++i) {
        char c=csv[i]; active=true;
        if(state==quoted) {
            if(c=='"') state=closed; else field+=c;
        } else if(state==closed && c=='"') { field+='"'; state=quoted; }
        else if(c==',') finish_field();
        else if(c=='\n'||c=='\r') { if(c=='\r' && i+1<csv.size() && csv[i+1]=='\n') ++i; finish_row(); }
        else if(state==start && c=='"') state=quoted;
        else if(state==closed || c=='"') throw JobError("CSV_INVALID",false);
        else { field+=c; state=unquoted; }
    }
    if(state==quoted) throw JobError("CSV_INVALID",false);
    if(active) finish_row();
    if(!header || customers.empty()) throw JobError("CSV_EMPTY",false);
    return customers;
}
}
