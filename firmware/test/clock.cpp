// Compile as C++23. These also run on a cross compiler without a board.
#include "../main/clock_rules.hpp"
using namespace pulseClock;

static_assert(!valid(0) && !valid(1704067199) && valid(1704067200));
static_assert(valid(4102444799LL) && !valid(4102444800LL));
static_assert(validZone(-720) && validZone(840) && validZone(345));
static_assert(!validZone(845) && !validZone(-735) && !validZone(13));
static_assert(parseLocal("202612161020",defaultZone)==1797387600);
static_assert(parseLocal("202612160220",0)==1797387600);
static_assert(parseLocal("202402292348",-300)==1709268480);
static_assert(parseLocal("202701010005",345)==1798741200);
static_assert(parseLocal("209912312359",0)==4102444740LL);
static_assert(parseLocal("209912312359",-60)==-1);
static_assert(parseLocal("202602290000",480)==-1);
static_assert(parseLocal("202604310000",480)==-1);
static_assert(parseLocal("202612312400",480)==-1);
static_assert(parseLocal("202601010060",480)==-1);
static_assert(parseLocal("202601000000",480)==-1);
static_assert(parseLocal("202600010000",480)==-1);
static_assert(parseLocal("202613010000",480)==-1);
static_assert(parseLocal("20261A010000",480)==-1);
static_assert(parseLocal("20260101",480)==-1);
static_assert(parseLocal("",480)==-1);
static_assert(parseLocal("202601010000",841)==-1);
