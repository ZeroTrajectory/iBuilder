/* Standalone model fixtures for upstream 4 MiB vrange cell-index rules.
 * This does not compile nvn_mtl.m or emulate nvn_hmap. It checks half-open
 * cell arithmetic, the 64/65-cell cutoff, reindexing and membership invariants.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define SHIFT 22u
#define CELL (UINT64_C(1) << SHIFT)
#define LIMIT 64u
#define MAX_ENT 128
#define MAX_MEM 8192
#define MAX_LARGE 128

typedef struct { uint64_t key; uintptr_t lo, hi; int live; } Ent;
typedef struct { uint64_t cell, key; int live; } Member;
typedef struct { uint64_t key; int live; } Large;
static Ent ent[MAX_ENT]; static Member mem[MAX_MEM]; static Large large[MAX_LARGE];
static size_t nent, nmem, nlarge;
static unsigned checks;
static void ck(int ok) { checks++; if (!ok) { fprintf(stderr,"FAIL check %u\\n",checks); exit(1); } }
static uint64_t c0(uintptr_t lo) { return (uint64_t)lo >> SHIFT; }
static uint64_t c1(uintptr_t hi) { return ((uint64_t)hi - 1) >> SHIFT; }
static uint64_t ncells(uintptr_t lo, uintptr_t hi) { return c1(hi) - c0(lo) + 1; }
static Ent *bykey(uint64_t k) { for (size_t i=0;i<nent;i++) if (ent[i].live && ent[i].key==k) return &ent[i]; return NULL; }
static int has_member(uint64_t c,uint64_t k) { for(size_t i=0;i<nmem;i++) if(mem[i].live&&mem[i].cell==c&&mem[i].key==k)return 1; return 0; }
static int has_large(uint64_t k) { for(size_t i=0;i<nlarge;i++) if(large[i].live&&large[i].key==k)return 1; return 0; }
static void index_del(uint64_t k,uintptr_t lo,uintptr_t hi) {
    if(ncells(lo,hi)>LIMIT) { for(size_t i=0;i<nlarge;i++) if(large[i].live&&large[i].key==k){large[i].live=0;return;} return; }
    for(uint64_t c=c0(lo);c<=c1(hi);c++) for(size_t i=0;i<nmem;i++) if(mem[i].live&&mem[i].cell==c&&mem[i].key==k){mem[i].live=0;break;}
}
static void index_add(uint64_t k,uintptr_t lo,uintptr_t hi) {
    if(ncells(lo,hi)>LIMIT){assert(nlarge<MAX_LARGE);large[nlarge++]=(Large){k,1};return;}
    for(uint64_t c=c0(lo);c<=c1(hi);c++){assert(nmem<MAX_MEM);mem[nmem++]=(Member){c,k,1};}
}
static void put(uint64_t k,uintptr_t lo,uintptr_t hi) {
    assert(hi>lo); Ent *e=bykey(k);
    if(e){index_del(k,e->lo,e->hi);e->lo=lo;e->hi=hi;index_add(k,lo,hi);}
    else{assert(nent<MAX_ENT);ent[nent++]=(Ent){k,lo,hi,1};index_add(k,lo,hi);}
}
static void del(uint64_t k) { Ent *e=bykey(k); if(e){index_del(k,e->lo,e->hi);e->live=0;} }
static void invariant(void) {
    for(size_t i=0;i<nent;i++) if(ent[i].live) {
        Ent *e=&ent[i];
        if(ncells(e->lo,e->hi)>LIMIT){ck(has_large(e->key));for(size_t j=0;j<nmem;j++)ck(!(mem[j].live&&mem[j].key==e->key));}
        else {ck(!has_large(e->key));for(uint64_t c=c0(e->lo);c<=c1(e->hi);c++)ck(has_member(c,e->key));}
    }
    for(size_t i=0;i<nmem;i++) if(mem[i].live) {
        Ent *e=bykey(mem[i].key);ck(e!=NULL);ck(ncells(e->lo,e->hi)<=LIMIT);
        ck(mem[i].cell>=c0(e->lo)&&mem[i].cell<=c1(e->hi));
    }
    for(size_t i=0;i<nlarge;i++) if(large[i].live) {
        Ent *e=bykey(large[i].key);ck(e!=NULL);ck(ncells(e->lo,e->hi)>LIMIT);
    }
}
int main(void) {
    /* Half-open and exact cell boundaries. */
    ck(ncells(0,1)==1); ck(ncells(0,CELL)==1); ck(ncells(0,CELL+1)==2);
    ck(ncells(CELL,CELL*2)==1); ck(ncells(CELL-1,CELL+1)==2);
    ck(c1(CELL)==0); ck(c0(CELL)==1);
    ck(ncells(0,CELL*64)==64); ck(ncells(0,CELL*64+1)==65);
    ck(ncells(CELL,CELL*65)==64); ck(ncells(CELL,CELL*65+1)==65);
    /* Exactly 64 cells use cells; 65 cells use the large list. */
    put(1,0,(uintptr_t)(CELL*64)); put(2,0,(uintptr_t)(CELL*64+1)); invariant();
    ck(has_member(0,1)&&!has_large(1)); ck(has_large(2));
    /* Replacement removes old memberships before adding new ones. */
    put(1,(uintptr_t)(CELL*8+7),(uintptr_t)(CELL*9)); invariant();
    ck(!has_member(0,1)); ck(has_member(8,1));
    put(2,(uintptr_t)(CELL*3),(uintptr_t)(CELL*4)); invariant();
    ck(!has_large(2)); ck(has_member(3,2));
    /* Deleting the last range in a cell leaves no live membership. */
    put(3,(uintptr_t)(CELL*100),(uintptr_t)(CELL*100+4)); del(3); invariant();
    ck(!has_member(100,3));
    /* Half-open overlap: [100,200) and [200,300) are adjacent, not overlapping. */
    ck(!(100<300 && 200>200)); ck(!(200<100 && 300>100));
    ck(100<201 && 200>200); /* [100,200) does not overlap [200,201): false below */
    ck(!(100<201 && 200>200));
    /* Large-list deletion and reclassification. */
    del(2); invariant(); ck(!has_large(2));
    printf("PASS vrange boundary/invariant fixtures: %u checks\\n",checks);
    return 0;
}
