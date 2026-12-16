#include "core.h"
#include "utils/file.h"
#include "utils/calls.h"
#include "vm/vm.h"
#include "core/ns.h"
#include "builtins.h"
#include "vm/load.h"

#ifndef FAKE_RUNTIME
  #define FAKE_RUNTIME 0
#endif
#ifndef HEAP_MAX
  #define HEAP_MAX U64_MAX
#endif

#define PRECOMPILED_FILE(END) STR1(../../build/BYTECODE_DIR/gen/END)

#define FOR_INIT(F) \
/* initialize primary things */ F(base) F(harr) F(mutF) F(cmpA) F(fillarr) F(tyarr) F(hash) F(sfns) F(fns) F(arithm) F(arithd) F(md1) F(md2) F(derv) F(comp) F(rtWrap) F(ns) F(nfn) F(sysfn) F(inverse) F(slash) F(search) F(transp) F(ryu) F(ffi) F(mmap) F(sort) \
/* first thing that executes BQN code (the precompiled stuff) */ F(load) \
/* precompiled stuff loaded; init things that need it */ F(sysfnPost) F(dervPost) F(typesFinished)

#define F(X) NOINLINE void X##_init(void);
FOR_INIT(F)
#undef F

GLOBAL u64 mm_heapMax = HEAP_MAX;
GLOBAL u64 mm_heapAlloc;

// compiler result:
// [
//   [...bytecode],
//   [...objects],
//   [ // block data
//     [
//       type, // 0: function; 1: 1-modifier; 2: 2-modifier
//       immediateness, // 0: non-immediate; 1: immediate
//       ambivalentIndex OR [...caseIndices], // indexes into body data array; cases being some set of monadic, dyadic, and inverses
//     ]*
//   ],
//   [ // body data
//     [
//       bytecodeOffset,
//       variableCount, // number of variable slots needed
//       ( // optional extra info for namespace stuff
//         [...variableIDs], // a number for each variable slot; indexes into nameList
//         [...exportMask] // a unique number for each variable
//       )?
//     ]*
//   ],
//   [[...startIndices], [...endIndices]],? // optional, for each bytecode; inclusive
//   [%, %, [[...nameList], %], %]? // optional; % marks things i haven't bothered to understand
// ]

#define FA(N,X) GLOBAL B bi_##N; B N##_c1(B t, B x); B N##_c2(B t, B w, B x);
#define FM(N,X) GLOBAL B bi_##N; B N##_c1(B t, B x);
#define FD(N,X) GLOBAL B bi_##N; B N##_c2(B t, B w, B x);
FOR_PFN(FA,FM,FD)
#undef FA
#undef FM
#undef FD
#define FA(N,X) GLOBAL B bi_##N; B N##_c1(Md1D* d, B x); B N##_c2(Md1D* d, B w, B x);
#define FM(N,X) GLOBAL B bi_##N; B N##_c1(Md1D* d, B x);
#define FD(N,X) GLOBAL B bi_##N; B N##_c2(Md1D* d, B w, B x);
FOR_PM1(FA,FM,FD)
#undef FA
#undef FM
#undef FD
#define FA(N,X) GLOBAL B bi_##N; B N##_c1(Md2D*, B x); B N##_c2(Md2D*, B w, B x);
#define FM(N,X) GLOBAL B bi_##N; B N##_c1(Md2D*, B x);
#define FD(N,X) GLOBAL B bi_##N; B N##_c2(Md2D*, B w, B x);
FOR_PM2(FA,FM,FD)
#undef FA
#undef FM
#undef FD

char* pfn_repr(u8 u) {
  switch(u) { default: return "(unknown function)";
    #define F(N,X) case pf_##N: return X;
    FOR_PFN(F,F,F)
    #undef F
  }
}
char* pm1_repr(u8 u) {
  switch(u) { default: return "(unknown 1-modifier)";
    #define F(N,X) case pm1_##N: return X;
    FOR_PM1(F,F,F)
    #undef F
  }
}
char* pm2_repr(u8 u) {
  switch(u) { default: return "(unknown 2-modifier)";
    #define F(N,X) case pm2_##N: return X;
    FOR_PM2(F,F,F)
    #undef F
  }
}



#define F(TY,N) GLOBAL TY ti_##N[t_COUNT];
  FOR_TI(F)
#undef F

GLOBAL B r1Objs[RT_LEN];
B rtWrap_wrap(B x, bool nnbi); // consumes
void rtWrap_print(void);

static NOINLINE B* m_lvBn(B* dst, ux n) { HArr_p p = m_harr0v(n); *dst = p.b; return p.a; } // m_harrUv might be fine for initial init as it doesn't run with GC, but explain is loaded later
static NOINLINE B m_blockinfo(ux info, B c, B d) {
  return m_hvec3N(m_f64(info&3), m_f64(info>>2), m_hvec2N(c, d));
}

#ifndef __has_builtin
  #define __has_builtin(x) 0
#endif
#if __has_builtin(__builtin_assume_separate_storage)
  #define assume_separate_storage(A, B) __builtin_assume_separate_storage(A, B)
#else
  #define assume_separate_storage(A, B)
#endif

extern Arr* staticSliceRoot;

static NOINLINE void init_intarrs(B* dst, const i32* all_data, const u32* lengths, ux n) {
  ptr_incBy(staticSliceRoot, n);
  for (ux i = 0; i < n; i++) {
    ux len = lengths[i];
    dst[i] = taga(arr_shVec(m_tyslice((i32*) all_data, staticSliceRoot, t_i32slice, len)));
    all_data+= len;
  }
}

static NOINLINE B m_importMap(void) {
  return c2(bi_hashMap, emptyHVec(), emptyHVec());
}

static NOINLINE B evalFunBlockConsume(Block* block) {
  B r = evalFunBlock(block, NULL);
  ptr_dec(block);
  return r;
}

NOINLINE B load_fullpath(B path, B name) {
  return q_N(name)? inc(path) : q_N(path)? inc(name) : IA(path)==1 && q_beq(IGetU(path,0), m_c32('.'))? inc(name) : path_rel(path, inc(name), "(load_fullpath)");
}

GLOBAL HArr* comps_curr;

GLOBAL B rt_undo, rt_slash, rt_depth,
         rt_group, rt_under, rt_find;
Block* load_buildBlock(B x, B indices, B source, B path, B name, Scope* sc, i32 nsResult) { // consumes x,indices,source
  B fullpath = load_fullpath(path, name);
  SGet(x)
  usz xia = IA(x);
  if (xia!=6 & xia!=4) thrM("load_buildBlock: bad item count");
  Block* r = xia==6? compileAll(Get(x,0),Get(x,1),Get(x,2),Get(x,3),indices,Get(x,5), source, fullpath, sc, nsResult)
                   : compileAll(Get(x,0),Get(x,1),Get(x,2),Get(x,3),indices, bi_N,    source, fullpath, sc, nsResult);
  decG(x);
  return r;
}

static NOINLINE Block* load_importBlock_src(char* name, B bc, B objs, B blocks, B bodies, B inds, B src) { // consumes all
  return compileAll(bc, objs, blocks, bodies, inds, bi_N, src, m_c8vec_0(name), NULL, 0);
}
static NOINLINE Block* load_importBlock(char* name, B bc, B objs, B blocks, B bodies) { // consumes all
  return compileAll(bc, objs, blocks, bodies, bi_N, bi_N, bi_N, m_c8vec_0(name), NULL, 0);
}

GLOBAL B load_compgen;
GLOBAL B def_re;

static void change_def_comp(B comp) { // consumes
  B* re = harr_ptr(def_re); // not pretty changing in-place, but still should be fine and it's for an unsafe feature anyway
  B prev = re[re_compFn];
  re[re_compFn] = comp;
  dec(prev);
}


#if NATIVE_COMPILER
#include "opt/comp.c"
B load_fullComp;
void switchComp(void) {
  change_def_comp(q_beq(harr_ptr(def_re)[re_compFn], load_fullComp)? incG(native_comp) : incG(load_fullComp));
}
#endif
B compObj_c1(B t, B x) {
  return evalFunBlockConsume(load_buildBlock(x, bi_N, bi_N, bi_N, bi_N, NULL, 0));
}
B compObj_c2(B t, B w, B x) {
  change_def_comp(x);
  return w;
}

#if __clang__
  #define NO_TAIL_CALLS __attribute__((disable_tail_calls))
#else
  #define NO_TAIL_CALLS __attribute__((optimize("-fno-optimize-sibling-calls")))
#endif

#if FORMATTER
GLOBAL B load_fmt, load_repr;
NO_TAIL_CALLS B bqn_fmt(B x) { return c1G(load_fmt, x); }
NO_TAIL_CALLS B bqn_repr(B x) { return c1G(load_repr, x); }
#else
B bqn_fmt(B x) { return x; }
B bqn_repr(B x) { return x; }
#endif

static NOINLINE void comps_push(B src, HArr* state, B re, u8 kind) {
  assert(comps_curr == NULL);
  HArr* r = m_harr0v(comps_max).c;
  COMPS_REF(r, path) = inc(state->a[0]);
  COMPS_REF(r, name) = inc(state->a[1]);
  COMPS_REF(r, args) = inc(state->a[2]);
  COMPS_REF(r, src)    = inc(src);
  COMPS_REF(r, re)     = inc(re);
  COMPS_REF(r, envPos) = m_f64(envCurr-envStart);
  COMPS_REF(r, kind)   = m_f64(kind);
  COMPS_REF(r, sourceMap) = bi_N;
  comps_curr = r;
}

#define COMPS_PUSH(STR, STATE, RE, KIND) \
  comps_push(STR, STATE, RE, KIND);      \
  if (CATCH) { COMPS_POP; rethrow(); }

#define COMPS_POP ({ ptr_dec(comps_curr); comps_curr = NULL; })

B vfyStr(B x, char* name, char* arg);
usz indexOfOne(B l, B e); // from search.c
NOINLINE Block* bqn_comp(B source, HArr* state, B re, Scope* sc, u8 kind, bool loose, bool noNS) {
  if (loose && (!sc || sc->psc)) thrM("VM compiler: REPL mode must be used at top level scope");
  source = squeeze_chrOut(source);
  COMPS_PUSH(source, state, re, kind);
  
  B vName = emptyHVec();
  B vDepth = emptyIVec();
  i32 depth = loose? -1 : 0;
  Scope* csc = sc;
  while (csc) {
    B vars = listVars(csc);
    usz am = IA(vars);
    vName = vec_join(vName, vars);
    for (ux i = 0; i < am; i++) vDepth = vec_addN(vDepth, m_i32(depth));
    csc = csc->psc;
    depth++;
  }
  
  B* o = harr_ptr(re);
  B remapper = o[re_remap];
  B sourceMap = bi_N;
  B code = incG(source);
  if (!q_N(remapper)) {
    B map = c2(remapper, inc(state->a[2]), code); // consumes code, which is re-set afterwards
    if (!isNsp(map)) thrM("REPL: Result of •ReBQN remap must be a namespace");
    sourceMap = inc(ns_getC(map, "map"));
    code = ns_getC(map, "code");
    if (!q_N(code) && q_N(sourceMap)) thrM("REPL: Source map must be present in remap if code is set");
    code = incG(q_N(code)? source : vfyStr(code, "REPL", "Remapped code"));
    code = squeeze_chrOut(code);
    B args1 = ns_getC(map, "args");
    if (!q_N(args1)) {
      B* cargs = &COMPS_CREF(args);
      dec(*cargs);
      *cargs = inc(args1);
    }
    decG(map);
  }
  ptr_dec(state);
  
  HArr_p newInds;
  bool hasMap = !q_N(sourceMap);
  if (hasMap) {
    ux codeLen = IA(code);
    if (!isArr(sourceMap) || RNK(sourceMap)!=1 || IA(sourceMap)!=2) thrM("REPL: Source mapping must be 2-item list");
    newInds = harrP_parts((HArr*) cpyHArr(sourceMap));
    for (ux i = 0; i < 2; i++) {
      B cm = newInds.a[i];
      if (!isArr(cm) || RNK(cm)!=1 || IA(cm)!=codeLen) bad_map_type: thrM("REPL: Elements of source mapping must be lists of integers of length equal to code");
      incByG(cm, 2); // three refs in total - gt, ne, select
      u8 cme = TI(cm,elType);
      if (!elInt(cme)) { cm = squeeze_numTry(cm,&cme,SQ_NUM); if (!elNum(cme)) goto bad_map_type; }
      if (codeLen > 0) {
        i64 bounds[2];
        if (!getRange_fns[cme](tyany_ptr(cm), bounds, codeLen) || bounds[0]<0 || bounds[1]>IA(source)) thrM("REPL: Source mapping contained number that's not a valid offset in source");
      }
    }
    B bad = C2(gt, newInds.a[0], newInds.a[1]);
    if (indexOfOne(bad, m_f64(1)) != codeLen) thrM("REPL: Source mapping start must not be greater than end");
    decG(bad);
    COMPS_CREF(sourceMap) = newInds.b;
  }
  
  
  B args = m_hvec4N(incG(o[re_rt]), incG(bi_sys), vName, vDepth);
  B comp = c2G(o[re_compFn], args, code);
  COMPS_CREF(sourceMap) = bi_N;
  
  B inds;
  #if NATIVE_COMPILER
    if (IA(comp) < 5) { inds = bi_N; goto noInds; }
  #endif
  inds = IGetU(comp, 4);
  if (hasMap) {
    B neq = C2(ne, newInds.a[0], newInds.a[1]);
    for (ux i = 0; i < 2; i++) {
      B cm = newInds.a[i];
      if (i==1) cm = C2(ceil, m_f64(0), C2(sub, cm, neq));
      newInds.a[i] = C2(select, IGet(inds,i), cm);
    }
    inds = newInds.b;
  } else {
    incG(inds);
  }
  noInds: MAYBE_UNUSED;
  
  Block* r = load_buildBlock(comp, inds, source, COMPS_CREF(path), COMPS_CREF(name), sc, sc!=NULL? (noNS? -1 : 1) : 0);
  r->comp->kind = kind; // TODO push down into an arg of compileAll
  COMPS_POP; popCatch();
  return r;
}

B bqn_exec(B code, HArr* state) { // consumes code,state
  return evalFunBlockConsume(bqn_comp(code, state, def_re, NULL, COMP_UNK, false, false));
}

GLOBAL B str_all, str_none;
void init_comp(B* new_re, B* prev_re, B prim, B sys, B remap) {
  new_re[re_map] = m_importMap();
  if (q_N(remap)) {
    new_re[re_remap] = inc(prev_re[re_remap]);
  } else {
    if (!q_N(prev_re[re_remap])) thrM("•ReBQN: Recursive remapping not supported");
    new_re[re_remap] = inc(remap);
  }
  if (q_N(prim)) {
    new_re[re_compFn]   = inc(prev_re[re_compFn]);
    new_re[re_rt]       = inc(prev_re[re_rt]);
    new_re[re_glyphs]   = inc(prev_re[re_glyphs]);
  } else {
    if (!isArr(prim) || RNK(prim)!=1) thrM("•ReBQN: 𝕩.primitives must be a list");
    usz pia = IA(prim);
    usz np[3] = {0}; // number of functions, 1-modifiers, and 2-modifiers
    SGetU(prim);
    for (usz i = 0; i < pia; i++) { // check and count
      B p = GetU(prim, i);
      if (!isArr(p) || RNK(p)!=1 || IA(p)!=2) thrM("•ReBQN: 𝕩.primitives must consist of glyph-primitive pairs");
      if (!isC32(IGet(p, 0))) thrM("•ReBQN 𝕩.primitives: Glyphs must be characters");
      B v = IGetU(p, 1);
      i32 t = isFun(v)? 0 : isMd1(v)? 1 : isMd2(v)? 2 : 3;
      if (t==3) thrM("•ReBQN 𝕩.primitives: Primitives must be operations");
      np[t]+= 1;
    }
    
    M_HARR(r, 3)
    u32* gl[3];
    usz sum = 0;
    for (usz i = 0; i < 3; i++) {
      usz l = np[i];
      HARR_ADD(r, i, m_c32arrv(gl+i, l));
      np[i] = sum;
      sum+= l;
    }
    B rb = HARR_FV(r);
    
    HArr_p prh = m_harr0v(pia);
    for (usz i = 0; i < pia; i++) {
      B gv = GetU(prim, i);
      B v = IGet(gv, 1);
      i32 t = isFun(v)? 0 : isMd1(v)? 1 : isMd2(v)? 2 : 3;
      *(gl[t]++) = o2cG(IGet(gv, 0));
      prh.a[np[t]++] = v;
    }
    
    new_re[re_rt]       = prh.b;
    new_re[re_glyphs]   = inc(rb);
    new_re[re_compFn]   = c1(load_compgen, rb);
  }
  
  if (q_N(sys)) {
    inherit_sys:
    new_re[re_sysNames] = inc(prev_re[re_sysNames]);
    new_re[re_sysVals]  = inc(prev_re[re_sysVals]);
  } else {
    if (!isArr(sys) || RNK(sys)!=1) thrM("•ReBQN: 𝕩.system must be a list");
    if (str_all.u==0) { str_all = gc_add(m_c8vec("all",3)); str_none = gc_add(m_c8vec("none",4)); }
    if (equal(sys, str_all)) goto inherit_sys;
    if (equal(sys, str_none)) {
      new_re[re_sysNames] = new_re[re_sysVals] = emptyHVec();
    } else {
      usz ia = IA(sys); SGetU(sys)
      M_HARR(nns, ia);
      M_HARR(nvs, ia);
      i8* inh; B inhA = m_i8arrv(&inh, ia);
      for (usz i = 0; i < ia; i++) { // write defined system values, inherited ones get inserted later
        B c = GetU(sys,i);
        B nn, nv;
        if (isStr(c)) {
          nn = incG(c);
          nv = bi_N;
          inh[i] = 1;
        } else {
          if (!isArr(c) || RNK(c)!=1 || IA(c)!=2) thrM("•ReBQN: 𝕩.system must be either \"all\", \"none\", or a list of names or pairs of name & value");
          SGet(c)
          nn = Get(c,0);
          nv = Get(c,1);
          inh[i] = 0;
        }
        HARR_ADD(nns, i, nn);
        HARR_ADD(nvs, i, nv);
      }
      B nnsA = HARR_FV(nns);
      B nnsDedup = C1(find, incG(nnsA));
      if (IA(nnsDedup) != ia) thrM("•ReBQN: 𝕩.system contained duplicate names");
      decG(nnsDedup);
      
      // system value inheriting
      B inhNs = C2(slash, incG(inhA), incG(nnsA));
      usz inhN = IA(inhNs);
      if (inhN>0) {
        B prevN = prev_re[re_sysNames];
        B prevV = prev_re[re_sysVals];
        B idxs = C2(indexOf, incG(prevN), inhNs);
        B inhNIs = C1(slash, inhA);
        SGetU(idxs) SGet(prevV) SGetU(inhNIs)
        for (usz i = 0; i < inhN; i++) {
          usz oi = o2sG(GetU(inhNIs,i));
          usz idx = o2sG(GetU(idxs,i));
          if (idx == IA(prevN)) thrF("•ReBQN: No system value \"%R\" to inherit", IGet(nnsA, oi));
          HARR_O(nvs).a[oi] = Get(prevV, idx);
        }
        decG(inhNIs); decG(idxs);
      } else {
        decG(inhNs);
        decG(inhA);
      }
      
      new_re[re_sysNames] = nnsA;
      new_re[re_sysVals]  = HARR_FV(nvs);
    }
  }
}
B comps_getPrimitives(void) {
  B* o = harr_ptr(COMPS_CREF(re));
  B r = o[re_rt];
  B g = o[re_glyphs];
  B* pr = harr_ptr(r);
  B* gg = harr_ptr(g);
  M_HARR(ph, IA(r));
  for (usz gi = 0; gi < 3; gi++) {
    usz l = IA(gg[gi]);
    u32* gp = c32arr_ptr(gg[gi]);
    for (usz i = 0; i < l; i++) {
      HARR_ADDA(ph, m_hvec2N(m_c32(gp[i]), inc(pr[i])));
    }
    pr+= l;
  }
  return HARR_FV(ph);
}

void comps_getSysvals(B* res) {
  B* o = harr_ptr(COMPS_CREF(re));
  res[0] = o[re_sysNames];
  res[1] = o[re_sysVals];
}

B rebqn_exec(B code, HArr* state, B re) {
  return evalFunBlockConsume(bqn_comp(code, state, re, NULL, COMP_UNK, false, false));
}
B rerepl_exec(B source, B state, B* ref) {
  B re = ref[0];
  B code = vfyStr(source, "REPL", "𝕩");
  HArr* state1 = prep_state(state, ref[1], "REPL");
  B* op = harr_ptr(re);
  i32 replMode = o2iG(op[re_mode]);
  if (replMode>0) {
    Scope* sc = c(Scope, op[re_scope]);
    Block* block = bqn_comp(code, state1, re, sc, COMP_UNK, replMode==2, true);
    ptr_dec(sc->body);
    sc->body = ptr_inc(block->bodies[0]);
    B res = execBlockInplace(block, sc);
    ptr_dec(block);
    return res;
  } else {
    return rebqn_exec(source, state1, re);
  }
}

void clearImportCache(void) {
  B* where = harr_ptr(def_re)+re_map;
  B prev = *where;
  *where = m_importMap();
  decG(prev);
}

B invalidFn_c1(B t, B x);

void comps_gcFn(void) {
  if (comps_curr!=NULL) mm_visitP(comps_curr);
}
void load_init() { // very last init function
  comps_curr = NULL;
  gc_addFn(comps_gcFn);
  gc_add_ref(&rt_invFnReg);
  gc_add_ref(&rt_invFnSwap);
  B fruntime[] = {
    /* +-×÷⋆√⌊⌈|¬  */ bi_add     , bi_sub    , bi_mul   , bi_div  , bi_pow    , bi_root     , bi_floor , bi_ceil , bi_stile  , bi_not,
    /* ∧∨<>≠=≤≥≡≢  */ bi_and     , bi_or     , bi_lt    , bi_gt   , bi_ne     , bi_eq       , bi_le    , bi_ge   , bi_feq    , bi_fne,
    /* ⊣⊢⥊∾≍⋈↑↓↕«  */ bi_ltack   , bi_rtack  , bi_shape , bi_join , bi_couple , bi_pair     , bi_take  , bi_drop , bi_ud     , bi_shifta,
    /* »⌽⍉/⍋⍒⊏⊑⊐⊒  */ bi_shiftb  , bi_reverse, bi_transp, bi_slash, bi_gradeUp, bi_gradeDown, bi_select, bi_pick , bi_indexOf, bi_count,
    /* ∊⍷⊔!˙˜˘¨⌜⁼  */ bi_memberOf, bi_find   , bi_group , bi_asrt , bi_const  , bi_swap     , bi_cell  , bi_each , bi_tbl    , bi_undo,
    /* ´˝`∘○⊸⟜⌾⊘◶  */ bi_fold    , bi_insert , bi_scan  , bi_atop , bi_over   , bi_before   , bi_after , bi_under, bi_val    , bi_cond,
    /* ⎉⚇⍟⎊        */ bi_rank    , bi_depth  , bi_repeat, bi_catch

  };
  bool rtComplete[] = { // if you unset any of these, also define WRAP_NNBI
    /* +-×÷⋆√⌊⌈|¬  */ 1,1,1,1,1,1,1,1,1,1,
    /* ∧∨<>≠=≤≥≡≢  */ 1,1,1,1,1,1,1,1,1,1,
    /* ⊣⊢⥊∾≍⋈↑↓↕«  */ 1,1,1,1,1,1,1,1,1,1,
    /* »⌽⍉/⍋⍒⊏⊑⊐⊒  */ 1,1,1,1,1,1,1,1,1,1,
    /* ∊⍷⊔!˙˜˘¨⌜⁼  */ 1,1,1,1,1,1,1,1,1,1,
    /* ´˝`∘○⊸⟜⌾⊘◶  */ 1,1,1,1,1,1,1,1,1,1,
    /* ⎉⚇⍟⎊        */ 1,1,1,1
  };
  assert(sizeof(fruntime)/sizeof(B) == RT_LEN);
  for (u64 i = 0; i < RT_LEN; i++) inc(fruntime[i]);
  B frtObj = m_caB(RT_LEN, fruntime);
  
  B load_rt;
  #if !NO_RT
    B provide[] = {
      /* actual provide: */
      bi_type,bi_fill,bi_log,bi_grLen,bi_grOrd,bi_asrt,bi_add,bi_sub,bi_mul,bi_div,bi_pow,bi_floor,bi_eq,bi_le,bi_fne,bi_shape,bi_pick,bi_ud,bi_tbl,bi_scan,bi_fillBy,bi_val,bi_catch
      /* result list from commented-out •Out line in cc.bqn: */,
      bi_root,bi_not,bi_and,bi_or,bi_feq,bi_couple,bi_shifta,bi_shiftb,bi_reverse,bi_transp,bi_gradeUp,bi_gradeDown,bi_indexOf,bi_count,bi_memberOf,bi_cell,bi_rank
    };
    
    #if !ALL_R0
      B runtime_0[] = {bi_floor,bi_ceil,bi_stile,bi_lt,bi_gt,bi_ne,bi_ge,bi_rtack,bi_ltack,bi_join,bi_pair,bi_take,bi_drop,bi_select,bi_const,bi_swap,bi_each,bi_fold,bi_atop,bi_over,bi_before,bi_after,bi_cond,bi_repeat};
    #else
      Block* runtime0_b = ({
        #include PRECOMPILED_FILE(runtime0)
      });
      HArr* r0r = toHArr(evalFunBlockConsume(runtime0_b));
      B* runtime_0 = r0r->a;
    #endif
    
    Block* runtime_b = ({
      #if ALL_R0 || ALL_R1 || NO_EXTENDED_PROVIDE || RT_VERIFY
        #include PRECOMPILED_FILE(runtime1)
      #else
        #include PRECOMPILED_FILE(runtime1x)
      #endif
    });
    
    #if ALL_R0
      ptr_dec(r0r);
    #endif
    
    B rtRes = evalFunBlockConsume(runtime_b);
    SGet(rtRes);
    B rtObjRaw = Get(rtRes,0);
    B setPrims = Get(rtRes,1);
    B setInv = Get(rtRes,2);
    decG(rtRes);
    dec(c1G(setPrims, m_hvec2N(incG(bi_decp), incG(bi_primInd)))); decG(setPrims);
    dec(c2G(setInv, incG(bi_setInvSwap), incG(bi_setInvReg))); decG(setInv);
    
    
    
    if (IA(rtObjRaw) != RT_LEN) fatal("incorrectly defined RT_LEN!");
    HArr_p runtimeH = m_harrUc(rtObjRaw);
    SGet(rtObjRaw)
    
    rt_undo  = gc_add(Get(rtObjRaw, n_undo ));
    rt_slash = gc_add(Get(rtObjRaw, n_slash));
    rt_group = gc_add(Get(rtObjRaw, n_group));
    rt_under = gc_add(Get(rtObjRaw, n_under));
    rt_find  = gc_add(Get(rtObjRaw, n_find ));
    rt_depth = gc_add(Get(rtObjRaw, n_depth));
    
    for (usz i = 0; i < RT_LEN; i++) {
      #if RT_WRAP
      r1Objs[i] = Get(rtObjRaw, i); gc_add(r1Objs[i]);
      #endif
      #if ALL_R1
        bool nnbi = true;
        B r = Get(rtObjRaw, i);
      #else
        bool nnbi = !rtComplete[i];
        #if !WRAP_NNBI
        if (nnbi) fatal("Refusing to load non-native builtin into runtime without -DWRAP_NNBI");
        #endif
        B r = nnbi? Get(rtObjRaw, i) : inc(fruntime[i]);
      #endif
      if (q_N(r)) fatal("· in runtime!\n");
      if (isVal(r)) v(r)->flags|= i+1;
      #if RT_WRAP || WRAP_NNBI
        r = rtWrap_wrap(r, nnbi);
        if (isVal(r)) v(r)->flags|= i+1;
      #endif
      runtimeH.a[i] = r;
    }
    NOGC_E;
    decG(rtObjRaw);
    B* runtime = runtimeH.a;
    B rtObj = runtimeH.b;
    load_rt = FAKE_RUNTIME? frtObj : rtObj;
    gc_add(   FAKE_RUNTIME? rtObj : frtObj);
  #else // NO_RT
    B* runtime = fruntime;
    (void)frtObj;
    (void)rtComplete;
    (void)runtime;
    for (usz i = 0; i < RT_LEN; i++) {
      B r = fruntime[i];
      if (isVal(r)) v(r)->flags|= i+1;
    }
    load_rt = frtObj;
    
    rt_slash = rt_group = rt_find = bi_invalidFn;
    rt_undo = bi_invalidMd1;
    rt_under = rt_depth = bi_invalidMd2;
    
    rt_invFnRegFn = rt_invFnSwapFn = invalidFn_c1;
    rt_invFnReg   = rt_invFnSwap   = incByG(bi_invalidFn, 2);
  #endif
  
  
  
  #ifdef PRECOMP
    gc_add(load_rt);
    Block* c = ({
      #include "../build/interp"
    });
    B interp = evalFunBlockConsume(c);
    printI(interp);
    printf("\n");
    dec(interp);
    #if HEAP_VERIFY
      cbqn_heapVerify();
    #endif
    bqn_exit(0);
  #else // use compiler
    B load_glyphs = m_hvec3N(m_c32vec_0(U"+-×÷⋆√⌊⌈|¬∧∨<>≠=≤≥≡≢⊣⊢⥊∾≍⋈↑↓↕«»⌽⍉/⍋⍒⊏⊑⊐⊒∊⍷⊔!"), m_c32vec_0(U"˙˜˘¨⌜⁼´˝`"), m_c32vec_0(U"∘○⊸⟜⌾⊘◶⎉⚇⍟⎊"));
    
    B load_comp;
    #if ONLY_NATIVE_COMP
      load_comp = bi_z;
    #else
      B prevAsrt = runtime[n_asrt];
      runtime[n_asrt] = bi_casrt; // horrible but GC is off so it's fiiiiiine
      Block* comp_b = ({
        #include PRECOMPILED_FILE(compiles)
      });
      runtime[n_asrt] = prevAsrt;
      load_compgen = gc_add(evalFunBlockConsume(comp_b));
      
      load_comp = c1(load_compgen, incG(load_glyphs));
      #if NATIVE_COMPILER
        load_fullComp = load_comp;
      #endif
    #endif
    HArr_p ps = m_harr0v(re_max);
    ps.a[re_compFn] = load_comp;
    ps.a[re_rt] = load_rt;
    ps.a[re_remap] = bi_N;
    ps.a[re_map] = m_importMap();
    ps.a[re_glyphs] = load_glyphs;
    ps.a[re_sysNames] = incG(def_sysNames);
    ps.a[re_sysVals] = incG(def_sysVals);
    def_re = gc_add(ps.b);
    
    #if FORMATTER
      Block* fmt_b = ({
        #include PRECOMPILED_FILE(formatter)
      });
      B fmtM = evalFunBlockConsume(fmt_b);
      B fmtR = c1(fmtM, m_caB(4, (B[]){incG(bi_type), incG(bi_decp), incG(bi_glyph), incG(bi_repr)}));
      decG(fmtM); SGet(fmtR)
      load_fmt  = gc_add(Get(fmtR, 0));
      load_repr = gc_add(Get(fmtR, 1));
      decG(fmtR);
    #endif
    
  #endif // PRECOMP
}

STATIC_GLOBAL HArr* defStateVal;
NOINLINE HArr* defaultUnknownState() {
  if (defStateVal==NULL) gc_add(taga(defStateVal = (HArr*) a(m_hvec3N(bi_N, bi_N, emptySVec()))));
  return ptr_inc(defStateVal);
}
NOINLINE HArr* m_state(B path, B name, B args) { return c(HArr, m_hvec3N(path, name, args)); }
static NOINLINE HArr* fileState(B path, B args) { // consumes args
  return m_state(path_parent(inc(path)), path_name(inc(path)), args);
}
B bqn_execFileRe(B path, B args, B re) {
  HArr* state = fileState(path, args);
  B code = path_chars(path);
  return evalFunBlockConsume(bqn_comp(code, state, re, NULL, COMP_UNK, false, false));
}
B bqn_execFile(B path, B args) { // consumes both
  HArr* state = fileState(path, args);
  return bqn_exec(path_chars(path), state);
}

void print_allocStats(void);
void before_exit(void);
void bqn_exit(i32 code) {
  #ifdef DUMP_ON_EXIT
    cbqn_heapDump(NULL);
  #endif
  rtWrap_print();
  print_allocStats();
  before_exit();
  exit(code);
}

STATIC_GLOBAL B load_explain;
B bqn_explain(B code, B vars) { // consumes code,vars
  #if NO_EXPLAIN
    thrM("Explainer not included in this CBQN build");
  #else
    B* o = harr_ptr(def_re);
    if (load_explain.u==0) {
      B* runtime = harr_ptr(o[re_rt]);
      Block* expl_b = ({
        #include PRECOMPILED_FILE(explain)
      });
      load_explain = gc_add(evalFunBlockConsume(expl_b));
    }
    
    HArr* st = defaultUnknownState();
    COMPS_PUSH(code, st, def_re, COMP_REPL);
    B vDepth = i64EachDec(-1, incG(vars));
    B compOpts = m_hvec4N(incG(o[re_rt]), incG(bi_sys), vars, vDepth);
    B c = c2(o[re_compFn], compOpts, inc(code));
    COMPS_POP; popCatch();
    ptr_dec(st);
    
    B ret = c2(load_explain, c, code);
    return ret;
  #endif
}



static void freed_visit(Value* x) {
  #if USE_SETJMP
  fatal("visiting t_freed\n");
  #endif
}
static void empty_free(Value* x) { fatal("Attempted to free empty object; double-free, wrong refcount management, or heap corruption!\n"); }
static void builtin_free(Value* x) { fatal("Attempted to free a builtin object; double-free, wrong refcount management, or heap corruption!\n"); }
DEF_FREE(def) { }
static void def_visit(Value* x) { fatal("undefined visit for object\n"); }
static void def_print(FILE* f, B x) { fprintf(f, "(%d=%s)", v(x)->type, type_repr(v(x)->type)); }
static bool def_canStore(B x) { return false; }
static B def_identity(B f) { return bi_N; }
static NOINLINE B makeDecompose(i32 i, B x) { return m_hvec2(m_i32(i), x); }
static B def_decompose(B x) { assert(!isCallable(x)); return makeDecompose(-1, x); }
static B funBI_decompose(B x) { return makeDecompose(NID(c(BFn, x))>=firstImpurePFN? 1 : 0, x); }
static B md1BI_decompose(B x) { return makeDecompose(NID(c(BMd1,x))>=firstImpurePM1? 1 : 0, x); }
static B md2BI_decompose(B x) { return makeDecompose(NID(c(BMd2,x))>=firstImpurePM2? 1 : 0, x); }
B block_decompose(B x) { return makeDecompose(1, x); }
static B def_get(Arr* x, usz n) { fatal("def_get"); }
static B def_getU(Arr* x, usz n) { fatal("def_getU"); }
static B def_m1_d(B m, B f     ) { thrM("cannot derive this"); }
static B def_m2_d(B m, B f, B g) { thrM("cannot derive this"); }
static Arr* def_slice(B x, usz s, usz ia) { fatal("cannot slice non-array!"); }

GLOBAL B rt_invFnReg, rt_invFnSwap;
GLOBAL FC1 rt_invFnRegFn;
GLOBAL FC1 rt_invFnSwapFn;
B def_fn_im(B t,      B x) { B fn =  rt_invFnRegFn(rt_invFnReg,  inc(t)); SLOW2("!runtime 𝕎⁼𝕩",  t, x);    B r = c1(fn,    x); dec(fn); return r; }
B def_fn_is(B t,      B x) { B fn = rt_invFnSwapFn(rt_invFnSwap, inc(t)); SLOW2("!runtime 𝕎⁼𝕩",  t, x);    B r = c1(fn,    x); dec(fn); return r; }
B def_fn_iw(B t, B w, B x) { B fn = rt_invFnSwapFn(rt_invFnSwap, inc(t)); SLOW3("!runtime 𝕨F⁼𝕩", w, x, t); B r = c2(fn, w, x); dec(fn); return r; }
B def_fn_ix(B t, B w, B x) { B fn =  rt_invFnRegFn(rt_invFnReg,  inc(t)); SLOW3("!runtime 𝕨F⁼𝕩", w, x, t); B r = c2(fn, w, x); dec(fn); return r; }
B def_m1_im(Md1D* d,      B x) { return def_fn_im(tag(d,FUN_TAG),    x); }
B def_m1_iw(Md1D* d, B w, B x) { return def_fn_iw(tag(d,FUN_TAG), w, x); }
B def_m1_ix(Md1D* d, B w, B x) { return def_fn_ix(tag(d,FUN_TAG), w, x); }
B def_m2_im(Md2D* d,      B x) { return def_fn_im(tag(d,FUN_TAG),    x); }
B def_m2_iw(Md2D* d, B w, B x) { return def_fn_iw(tag(d,FUN_TAG), w, x); }
B def_m2_ix(Md2D* d, B w, B x) { return def_fn_ix(tag(d,FUN_TAG), w, x); }

NOINLINE B c1_bad(B f,      B x) { thrM("This function can't be called monadically"); }
NOINLINE B c2_bad(B f, B w, B x) { thrM("This function can't be called dyadically"); }
NOINLINE B m1c1_bad(Md1D* d,      B x) { thrM("This 1-modifier can't be called monadically"); }
NOINLINE B m1c2_bad(Md1D* d, B w, B x) { thrM("This 1-modifier can't be called dyadically"); }
NOINLINE B m2c1_bad(Md2D* d,      B x) { thrM("This 2-modifier can't be called monadically"); }
NOINLINE B m2c2_bad(Md2D* d, B w, B x) { thrM("This 2-modifier can't be called dyadically"); }

#if DONT_FREE
static B empty_get(Arr* x, usz n) {
  x->type = x->flags;
  if (x->type==t_empty) fatal("getting from empty without old type data");
  B r = TIv(x,get)(x, n);
  x->type = t_empty;
  return r;
}
static B empty_getU(Arr* x, usz n) {
  x->type = x->flags;
  if (x->type==t_empty) fatal("getting from empty without old type data");
  B r = TIv(x,getU)(x, n);
  x->type = t_empty;
  return r;
}
#endif

static void funBI_visit(Value* x) {
  mm_visit(((BFn*)x)->rtInvReg);
  mm_visit(((BFn*)x)->rtInvSwap);
}
static B funBI_imRt(B t,      B x) { return c1(c(BFn, t)->rtInvReg,     x); }
static B funBI_isRt(B t,      B x) { return c1(c(BFn, t)->rtInvSwap,    x); }
static B funBI_iwRt(B t, B w, B x) { return c2(c(BFn, t)->rtInvSwap, w, x); }
static B funBI_ixRt(B t, B w, B x) { return c2(c(BFn, t)->rtInvReg,  w, x); }
static B funBI_imInit(B t,      B x) { B f=c(BFn,t)->rtInvReg;  if(q_z(f)) f=c(BFn,t)->rtInvReg =c1rt(invFnReg,  incG(t)); c(BFn,t)->im=funBI_imRt; return c1(f, x); }
static B funBI_isInit(B t,      B x) { B f=c(BFn,t)->rtInvSwap; if(q_z(f)) f=c(BFn,t)->rtInvSwap=c1rt(invFnSwap, incG(t)); c(BFn,t)->is=funBI_isRt; return c1(f, x); }
static B funBI_ixInit(B t, B w, B x) { B f=c(BFn,t)->rtInvReg;  if(q_z(f)) f=c(BFn,t)->rtInvReg =c1rt(invFnReg,  incG(t)); c(BFn,t)->ix=funBI_ixRt; return c2(f, w, x); }
static B funBI_iwInit(B t, B w, B x) { B f=c(BFn,t)->rtInvSwap; if(q_z(f)) f=c(BFn,t)->rtInvSwap=c1rt(invFnSwap, incG(t)); c(BFn,t)->iw=funBI_iwRt; return c2(f, w, x); }


void* m_customObj(u64 size, V2v visit, V2v freeO) {
  assert(size >= sizeof(CustomObj));
  CustomObj* r = mm_alloc(size, t_customObj);
  r->visit = visit;
  r->freeO = freeO;
  return r;
}
static void customObj_visit(Value* v) { ((CustomObj*)v)->visit(v); }
DEF_FREE(customObj) { ((CustomObj*)x)->freeO(x); }

void def_fallbackTriv(Value* v) { // used while vtables aren't yet fully loaded; should become completely unused after typesFinished_init
  TIv(v,freeF)(v);
}

static NOINLINE B m_bfn(FC1 c1, FC2 c2, u8 nid) {
  BFn* f = mm_alloc(sizeof(BFn), t_funBI);
  f->c1 = c1;
  f->c2 = c2;
  f->nid = nid;
  f->ident = bi_N;
  f->uc1 = def_fn_uc1;
  f->ucw = def_fn_ucw;
  f->im = funBI_imInit;
  f->iw = funBI_iwInit;
  f->ix = funBI_ixInit;
  f->is = funBI_isInit;
  f->rtInvReg  = bi_z;
  f->rtInvSwap = bi_z;
  return gc_add(tag(f,FUN_TAG));
}
static NOINLINE B m_bm1(D1C1 c1, D1C2 c2, u8 nid) {
  BMd1* m = mm_alloc(sizeof(BMd1), t_md1BI);
  m->c1 = c1;
  m->c2 = c2;
  m->nid = nid;
  m->im = def_m1_im;
  m->iw = def_m1_iw;
  m->ix = def_m1_ix;
  return gc_add(tag(m,MD1_TAG));
}

static NOINLINE B m_bm2(D2C1 c1, D2C2 c2, u8 nid) {
  BMd2* m = mm_alloc(sizeof(BMd2), t_md2BI);
  m->c1 = c1;
  m->c2 = c2;
  m->nid = nid;
  m->im = def_m2_im;
  m->iw = def_m2_iw;
  m->ix = def_m2_ix;
  m->uc1 = def_m2_uc1;
  m->ucw = def_m2_ucw;
  return gc_add(tag(m,MD2_TAG));
}

void base_init() { // very first init function
  for (u64 i = 0; i < t_COUNT; i++) {
    TIi(i,freeO)  = def_freeO;
    TIi(i,freeT)  = def_fallbackTriv;
    TIi(i,freeF)  = def_freeF;
    TIi(i,visit) = def_visit;
    TIi(i,get)   = def_get;
    TIi(i,getU)  = def_getU;
    TIi(i,print) = def_print;
    TIi(i,m1_d)  = def_m1_d;
    TIi(i,m2_d)  = def_m2_d;
    TIi(i,isArr) = false;
    TIi(i,arrD1) = false;
    TIi(i,elType)    = el_B;
    TIi(i,identity)  = def_identity;
    TIi(i,decompose) = def_decompose;
    TIi(i,slice)     = def_slice;
    TIi(i,canStore)  = def_canStore;
    TIi(i,fn_uc1) = def_fn_uc1;
    TIi(i,fn_ucw) = def_fn_ucw;
    TIi(i,m1_uc1) = def_m1_uc1;
    TIi(i,m1_ucw) = def_m1_ucw;
    TIi(i,m2_uc1) = def_m2_uc1;
    TIi(i,m2_ucw) = def_m2_ucw;
    TIi(i,fn_im) = def_fn_im; TIi(i,m1_im) = def_m1_im; TIi(i,m2_im) = def_m2_im;
    TIi(i,fn_is) = def_fn_is;
    TIi(i,fn_iw) = def_fn_iw; TIi(i,m1_iw) = def_m1_iw; TIi(i,m2_iw) = def_m2_iw;
    TIi(i,fn_ix) = def_fn_ix; TIi(i,m1_ix) = def_m1_ix; TIi(i,m2_ix) = def_m2_ix;
    TIi(i,byRef) = false;
  }
  TIi(t_empty,freeO) = empty_free; TIi(t_invalid,freeO) = empty_free; TIi(t_freed,freeO) = def_freeO;
  TIi(t_empty,freeF) = empty_free; TIi(t_invalid,freeF) = empty_free; TIi(t_freed,freeF) = def_freeF;
  TIi(t_invalid,visit) = freed_visit;
  TIi(t_freed,visit) = freed_visit;
  #if DONT_FREE
    TIi(t_empty,get) = empty_get;
    TIi(t_empty,getU) = empty_getU;
  #endif
  TIi(t_shape,visit) = noop_visit;
  TIi(t_temp,visit) = noop_visit;
  TIi(t_talloc,visit) = noop_visit;
  
  TIi(t_md1BI,visit) = TIi(t_md2BI,visit) = noop_visit;
  TIi(t_md1BI,freeO) = TIi(t_md2BI,freeO) = TIi(t_funBI,freeO) = builtin_free;
  TIi(t_md1BI,freeF) = TIi(t_md2BI,freeF) = TIi(t_funBI,freeF) = builtin_free;
  TIi(t_md1BI,byRef) = TIi(t_md2BI,byRef) = TIi(t_funBI,byRef) = true;
  TIi(t_funBI,visit) = funBI_visit;
  TIi(t_funBI,decompose) = funBI_decompose;
  TIi(t_md1BI,decompose) = md1BI_decompose;
  TIi(t_md2BI,decompose) = md2BI_decompose;
  
  TIi(t_hashmap,visit) = noop_visit;
  TIi(t_customObj,freeO) = customObj_freeO;
  TIi(t_customObj,freeF) = customObj_freeF;
  TIi(t_customObj,visit) = customObj_visit;
  TIi(t_arbObj,visit) = noop_visit;
  
  // making sure that expected properties of constants hold
  assert((MD1_TAG>>1) == (MD2_TAG>>1)); // dependencies: isMd
  assert(MD1_TAG+1 == MD2_TAG); // dependencies: isCallable
  assert(MD2_TAG+1 == FUN_TAG); // dependencies: isCallable
  
  thrownMsg = bi_N;
  
  // dependencies: v_tagCheck & the JIT equivalent
  assert(v_bad17_read == (bi_noVar.u >>47));
  assert(v_bad17_read == (bi_optOut.u>>47));
  assert(v_bad17_read != (bi_N.u     >>47));
  assert(v_bad18_write == (bi_noVar.u >>46));
  assert(v_bad18_write != (bi_optOut.u>>46));
  assert(v_bad18_write != (bi_N.u     >>46));
  
  #define FA(N,X) bi_##N = m_bfn(N##_c1, N##_c2, pf_##N);
  #define FM(N,X) bi_##N = m_bfn(N##_c1, c2_bad, pf_##N);
  #define FD(N,X) bi_##N = m_bfn(c1_bad, N##_c2, pf_##N);
  FOR_PFN(FA,FM,FD)
  #undef FA
  #undef FM
  #undef FD
  
  #define FA(N,X) bi_##N = m_bm1(N##_c1,   N##_c2,   pm1_##N);
  #define FM(N,X) bi_##N = m_bm1(N##_c1,   m1c2_bad, pm1_##N);
  #define FD(N,X) bi_##N = m_bm1(m1c1_bad, N##_c2,   pm1_##N);
  FOR_PM1(FA,FM,FD)
  #undef FA
  #undef FM
  #undef FD
  
  #define FA(N,X) bi_##N = m_bm2(N##_c1,   N##_c2,   pm2_##N);
  #define FM(N,X) bi_##N = m_bm2(N##_c1,   m2c2_bad, pm2_##N);
  #define FD(N,X) bi_##N = m_bm2(m2c1_bad, N##_c2,   pm2_##N);
  FOR_PM2(FA,FM,FD)
  #undef FA
  #undef FM
  #undef FD
}
void typesFinished_init() {
  for (u64 i = 0; i < t_COUNT; i++) {
    if (TIi(i,freeT) == def_fallbackTriv) TIi(i,freeT) = TIi(i,freeF);
  }
  #if NATIVE_COMPILER
    nativeCompiler_init();
    #if ONLY_NATIVE_COMP
      change_def_comp(incG(native_comp));
    #endif
  #endif
}

GLOBAL bool cbqn_initialized;
void cbqn_init() {
  if (cbqn_initialized) return;
  #define F(X) X##_init();
    FOR_INIT(F)
  #undef F
  cbqn_initialized = true;
  gc_enable();
}
#undef FOR_INIT
