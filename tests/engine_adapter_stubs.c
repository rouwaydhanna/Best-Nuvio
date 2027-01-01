/* Link adapters for catalog/metadata unit tests that deliberately omit the
 * watch repository/service. Real engine integration tests link their engines. */
#include "progress.h"
#include "watch_service.h"
__attribute__((weak)) int cw_service_ready(int p,unsigned v){(void)p;(void)v;return 0;}
__attribute__((weak)) void cw_service_refresh(void){}
__attribute__((weak)) int cw_service_remove(const char *id,int s,int e){(void)id;(void)s;(void)e;return 0;}
__attribute__((weak)) int cw_service_restore(const char *id){(void)id;return 0;}
__attribute__((weak)) int cw_service_drop(const char *id){(void)id;return 0;}
__attribute__((weak)) void cw_service_undrop(const char *id){(void)id;}
__attribute__((weak)) void cw_service_reset(void){}
__attribute__((weak)) int cw_service_snapshot(CatItem *out,int max){(void)out;(void)max;return 0;}
__attribute__((weak)) double prog_fraction(const ProgLog *r){
 if(!r)return 0;double x=r->durSec>0?r->posSec/r->durSec:r->percent>=0?r->percent/100:0;
 return x<0?0:x>1?1:x;
}
__attribute__((weak)) int prog_write_log_local(const ProgLog *r){(void)r;return 0;}
__attribute__((weak)) void prog_key(char *dst,unsigned n,const char *id,int s,int e){(void)id;(void)s;(void)e;if(n)dst[0]=0;}
__attribute__((weak)) int prog_by_key(const char *key,ProgLog *out){(void)key;(void)out;return 0;}
/* The Home's Schedule row reads the Agenda list (schedule.c); Home tests run with
 * an empty agenda. */
#include "schedule.h"
__attribute__((weak)) unsigned schedule_list_revision(void){return 0;}
__attribute__((weak)) int schedule_n(void){return 0;}
__attribute__((weak)) const AgItem *schedule_list(int i){(void)i;return 0;}
__attribute__((weak)) int schedule_days(const char *iso){(void)iso;return AG_NO_DATA;}
__attribute__((weak)) int schedule_day(const char *iso){(void)iso;return 0;}
__attribute__((weak)) int schedule_week(const char *iso){(void)iso;return -1;}
__attribute__((weak)) const char *schedule_week_name(int d){(void)d;return "";}
__attribute__((weak)) int schedule_updating(void){return 0;}
__attribute__((weak)) int schedule_month(const char *iso){(void)iso;return 0;}
__attribute__((weak)) const char *schedule_month_name(int m){(void)m;return "";}
__attribute__((weak)) int schedule_pending(void){return 0;}
/* What was watched, on the left of that row (yours.c, history.c): nothing, and no account. */
#include "yours.h"
#include "history.h"
__attribute__((weak)) int yours_past(YoursPast *o,int m){(void)o;(void)m;return 0;}
__attribute__((weak)) unsigned yours_past_signature(void){return 0;}
__attribute__((weak)) int history_state(void){return HIST_NO_ACCOUNT;}
__attribute__((weak)) void history_request(void){}
