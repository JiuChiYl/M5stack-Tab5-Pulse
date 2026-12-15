#pragma once
#include <cstdint>
#include <string_view>

namespace pulseClock {
constexpr int defaultZone=480; // fixed UTC offset in minutes, display only
constexpr bool validZone(int offset) {
    return offset>=-720 && offset<=840 && offset%15==0;
}
constexpr bool valid(int64_t utc) {
    return utc>=1704067200LL && utc<4102444800LL; // 2024 through 2099 (RX8130)
}

// YYYYMMDDhhmm on the device keypad. Never let a library silently normalize
// e.g. 31 February into a different day, or apply the display offset to TLS.
constexpr int64_t parseLocal(std::string_view digits,int offset) {
    if(digits.size()!=12 || !validZone(offset)) return -1;
    for(char c:digits) if(c<'0' || c>'9') return -1;
    auto pair=[&](int i){return 10*(digits[i]-'0')+(digits[i+1]-'0');};
    int year=100*pair(0)+pair(2),month=pair(4),day=pair(6),hour=pair(8),minute=pair(10);
    if(year<2024 || year>2099 || month<1 || month>12 || hour>23 || minute>59) return -1;
    int lengths[]={31,28+(year%4==0),31,30,31,30,31,31,30,31,30,31};
    if(day<1 || day>lengths[month-1]) return -1;
    int days=day-1;
    for(int y=1970;y<year;y++) days+=365+(y%4==0);
    for(int m=1;m<month;m++) days+=lengths[m-1];
    int64_t utc=(int64_t(days)*1440+hour*60+minute-offset)*60;
    return valid(utc)?utc:-1;
}
} // namespace pulseClock
