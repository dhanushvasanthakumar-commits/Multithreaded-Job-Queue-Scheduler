#include "core.hpp"
#include <iostream>
using namespace scheduler;
void check(bool b){if(!b)throw std::runtime_error("assertion failed");}
void invalid(std::string s,std::string code){try{parse_csv(s);}catch(const JobError& e){check(e.code==code && !e.retryable);return;}throw std::runtime_error("expected CSV rejection");}
int main(){
    check(retry_delay(1)==1 && retry_delay(2)==2 && retry_delay(4)==8 && retry_delay(100)==32);
    auto rows=parse_csv("name,email\r\nAlice,alice@example.test\r\n\"Doe, Bob\",bob@example.test\r\n\"A \"\"quote\"\"\",q@example.test");
    check(rows.size()==3 && rows[1].name=="Doe, Bob" && rows[2].name=="A \"quote\"");
    check(parse_csv("\xEF\xBB\xBFname,email\n\"A\nB\",a@b")[0].name=="A\nB");
    invalid("wrong,email\na,a@b","CSV_HEADER");invalid("name,email\n","CSV_EMPTY");
    invalid("name,email\na,no-email","CSV_INVALID_ROW");invalid("name,email\n\"a,a@b","CSV_INVALID");
    invalid("name,email\na,a@b,x","CSV_INVALID");invalid("name,email\n\"a\"x,a@b","CSV_INVALID");
    std::string large="name,email\n";for(int i=0;i<5001;++i)large+="a,a@b\n";invalid(large,"CSV_TOO_MANY_ROWS");
    std::cout<<"CSV parsing, validation and retry backoff tests passed\n";
}
