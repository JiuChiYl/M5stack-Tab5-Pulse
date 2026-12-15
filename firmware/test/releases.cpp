#include "../main/release.hpp"
using namespace release;
struct Row {string tag,url;bool preview=false;};

constexpr bool testCatalog() {
    std::vector<Row> rows{{"v2.0.2","a"},{"v2.1.0","b"},{"v99.0.0","",false},
        {"v3.0.0","test",true},{"v2.2.0-rc1","p"},{"v2.10.0","ok"}};
    if(suggested(rows,"2.9.0")!=5 || suggested(rows,"2.1.0")!=5 || suggested(rows,"2.10.0")!=-1) return false;
    std::vector<Row> old{{"v2.10.0","dup"},{"v1.8.1","archive"}};
    merge(rows,old,false);
    if(rows.size()!=7 || rows[6].tag!="v1.8.1") return false;
    std::vector<Row> next{{"v2.10.1+build.7","c"}};
    merge(rows,next,true);
    return rows.size()==1 && suggested(rows,"2.10.0")==0 &&
        suggested(rows,"invalid")==-1 && suggested(rows,"v2.10.1")==-1;
}
constexpr bool testVersions() {
    Version v{};
    return parse("v2.10.1",v) && v==Version{2,10,1} && parse("2.0.0+foo",v) &&
        !parse("v.1.0",v) && !parse("1.0",v) && !parse("v01.2.3",v) &&
        !parse("2.0.1-dev",v) && !parse("2.1.0+.",v) && !parse("v2.1.0.5",v);
}
constexpr bool testNotes() {
    const string body="## English\r\n- **Hello**\r\n\r\n## 中文\r\n- 更新内容\r\n";
    return notes(body,true)=="- 更新内容" && notes(body,false)=="- Hello" &&
        notes("## English\n- Hello",true)=="- Hello" &&
        notes("## 中文\n* 你好",false)=="- 你好" &&
        notes("# Changes\n- improves startup",true)=="Changes\n- improves startup" &&
        notes("",false).empty() && clip("你好世界",4)=="你...";
}
static_assert(testVersions());
static_assert(testCatalog());
static_assert(testNotes());
static_assert(lastOffset(0)==0 && lastOffset(3)==0 && lastOffset(31)==27);
static_assert(!needMore(1,20,true) && needMore(13,20,true) && !needMore(13,20,false));
