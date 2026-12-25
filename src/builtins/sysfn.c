#include "core.h"
#include "utils/hash.h"
#include "utils/file.h"
#include "utils/wyhash.h"
#include "utils/time.h"
#include "utils/calls.h"
#include "builtins.h"
#include "core/ns.h"
#include "utils/nfns.h"
#include "vm/load.h"

#include <unistd.h>
#if defined(_WIN32) || defined(_WIN64)
  #include <windows.h>
  #include "windows/getline.c"
#endif
#include <errno.h>

static bool eqStr(B w, u32* x) {
  if (isAtm(w) || RNK(w)!=1) return false;
  SGetU(w)
  u64 i = 0;
  while (x[i]) {
    B c = GetU(w, i);
    if (!isC32(c) || x[i]!=(u32)c.u) return false;
    i++;
  }
  return i==IA(w);
}


B type_c1(B t, B x) {
  i32 r = -1;
  if      (isArr(x)) r = 0;
  else if (isF64(x)) r = 1;
  else if (isC32(x)) r = 2;
  else if (isFun(x)) r = 3;
  else if (isMd1(x)) r = 4;
  else if (isMd2(x)) r = 5;
  else if (isNsp(x)) r = 6;
  if (RARE(r==-1)) {
    if (q_beq(x, bi_optOut)) thrM("Reading variable that was optimized out by F↩ after error");
    printI(x); fatal(": getting type");
  }
  decR(x);
  return m_i32(r);
}

B decp_c1(B t, B x) {
  if (!isVal(x)) return m_hvec2N(m_i32(-1), x);
  if (isPrim(x)) return m_hvec2N(m_i32(0), x);
  return TI(x,decompose)(x);
}

B primInd_c1(B t, B x) {
  if (!isVal(x)) return m_i32(RT_LEN);
  if (isPrim(x)) { B r = m_i32(RTID(x)); decG(x); return r; }
  decG(x);
  return m_i32(RT_LEN);
}

B nsFmt(B x);
#if RT_WRAP
B rtWrap_unwrap(B x);
#endif
B glyph_c1(B t, B x) {
  if (!isVal(x)) return m_c32vec_0(U"(•Glyph: not given a function)");
  #if RT_WRAP
    x = rtWrap_unwrap(x);
  #endif
  if (isPrim(x)) {
    B r = m_c32(U"+-×÷⋆√⌊⌈|¬∧∨<>≠=≤≥≡≢⊣⊢⥊∾≍⋈↑↓↕«»⌽⍉/⍋⍒⊏⊑⊐⊒∊⍷⊔!˙˜˘¨⌜⁼´˝`∘○⊸⟜⌾⊘◶⎉⚇⍟⎊"[RTID(x)]);
    decG(x);
    return r;
  }
  u8 ty = TY(x);
  if (ty==t_funBI) { B r = utf8Decode0(pfn_repr(NID(c(BFn, x)))); decG(x); return r; }
  if (ty==t_md1BI) { B r = utf8Decode0(pm1_repr(NID(c(BMd1,x)))); decG(x); return r; }
  if (ty==t_md2BI) { B r = utf8Decode0(pm2_repr(NID(c(BMd2,x)))); decG(x); return r; }
  if (ty==t_nfn) { B r = nfn_name(x); decG(x); return r; }
  if (ty==t_funBl) { decG(x); return m_c8vec_0("(function block)"); }
  if (ty==t_md1Bl) { decG(x); return m_c8vec_0("(1-modifier block)"); }
  if (ty==t_md2Bl) { decG(x); return m_c8vec_0("(2-modifier block)"); }
  if (ty==t_ns) return nsFmt(x);
  return m_c32vec_0(U"(•Glyph: given object with unexpected type)");
}

#if !NO_RYU
B ryu_d2s(double f);
bool ryu_s2d_n(u8* buffer, int len, f64* result);
#endif

B repr_c1(B t, B x) {
  if (isF64(x)) {
    #if NO_RYU
      NUM_FMT_BUF(buf, x.f);
      return utf8Decode0(buf);
    #else
      return ryu_d2s(o2fG(x));
    #endif
  } else {
    #if FORMATTER
      return bqn_repr(x);
    #else
      thrM("•Repr 𝕩: Cannot represent non-numbers with -DFORMATTER=0");
    #endif
  }
}

B fmt_c1(B t, B x) {
  #if FORMATTER
    return bqn_fmt(x);
  #else
    thrM("•Fmt 𝕩: •Fmt isn't supported with -DFORMATTER=0");
  #endif
}

#if NO_RYU
B parseFloat_c1(B t, B x) { thrM("•ParseFloat 𝕩: Not supported with Ryu disabled"); }
#else
B parseFloat_c1(B t, B x) {
  if (isAtm(x)) thrM("•ParseFloat 𝕩: Expected a character list argument");
  if (TI(x,elType)!=el_c8) {
    u8 xe;
    x = squeeze_chrTry(x, &xe, SQ_BEST);
    if (xe!=el_c8) {
      if (IA(x)==0) goto empty;
      if (elChr(xe)) malformed: thrM("•ParseFloat 𝕩: Malformed input");
      thrM("•ParseFloat 𝕩: Expected a character list argument");
    }
  }
  usz ia = IA(x);
  if (RNK(x)!=1) thrM("•ParseFloat 𝕩: Input must have rank 1");
  if (ia==0) empty: thrM("•ParseFloat 𝕩: Input was empty");
  if (ia >= (1<<20)) thrM("•ParseFloat 𝕩: Input too long"); // assumption by ryu_s2d_n
  u8* data = c8any_ptr(x);
  f64 res;
  if (!ryu_s2d_n(data, ia, &res)) goto malformed;
  decG(x);
  return m_f64(res);
}
#endif

B fill_c1(B t, B x) {
  B r = getFillE(x, "Fill element not known");
  dec(x);
  return r;
}
B fill_c2(B t, B w, B x) {
  if (isArr(x)) return withFill(x, asFill(w));
  dec(w);
  return x;
}

B grLen_both(i64 ria, B x) { // assumes integer x
  B r;
  usz ia = IA(x);
  if (ia==0) {
    r = taga(arr_shVec(allZeroes(IMAX(0, ria))));
    goto r_r;
  }
  SGetU(x)
  f64 xmaxf = -1;
  for (usz i = 0; i < ia; i++) {
    f64 c = o2fG(GetU(x, i));
    if (c>xmaxf) xmaxf = c;
  }
  if (xmaxf >= USZ_MAX-1) thrOOM();
  if ((i64)xmaxf > ria-1) ria = 1 + (i64)xmaxf;
  {
    u64* rp; r = m_bitarrv(&rp, ria);
    for (usz i = 0; i < BIT_N(ria); i++) rp[i] = 0;
    for (usz i = 0; i < ia; i++) {
      i64 n = o2i64G(GetU(x, i)); assert(n>=-1);
      if (n>=0) {
        if (bitp_get(rp,n)) { decG(r); goto r_i32; }
        bitp_set(rp,n,1);
      }
    }
    goto r_r;
  }
  r_i32:;
  i32* rp; r = m_i32arrv(&rp, ria);
  for (usz i = 0; i < ria; i++) rp[i] = 0;
  for (usz i = 0; i < ia; i++) {
    i64 n = o2i64G(GetU(x, i)); assert(n>=-1);
    if (n>=0) rp[n]++;
  }
  r_r: decG(x); return r;
}
B grLen_c1(B t,      B x) { return grLen_both(        0, x); }
B grLen_c2(B t, B w, B x) { return grLen_both(o2i64G(w), x); }

B grOrd_c2(B t, B w, B x) { // assumes valid arguments
  usz wia = IA(w);
  usz xia = IA(x);
  if (wia==0) { decG(w); decG(x); return emptyIVec(); }
  if (xia==0) { decG(w); return x; }
  SGetU(w)
  SGetU(x)
  TALLOC(usz, tmp, wia);
  tmp[0] = 0;
  for (usz i = 1; i < wia; i++) tmp[i] = tmp[i-1]+o2sG(GetU(w,i-1));
  usz ria = tmp[wia-1]+o2sG(GetU(w,wia-1));
  i32* rp; B r = m_i32arrv(&rp, ria);
  if (xia>=I32_MAX) thrM("𝕨⊔𝕩: Too large");
  for (usz i = 0; i < xia; i++) {
    i64 c = o2i64(GetU(x,i));
    if (c>=0) rp[tmp[c]++] = i;
  }
  decG(w); decG(x); TFREE(tmp);
  return r;
}

B asrt_c1(B t, B x) {
  if (LIKELY(q_fval(x,1))) return x;
  if (isF64(x)) thrM("Assertion error");
  thr(x);
}
B asrt_c2(B t, B w, B x) {
  if (LIKELY(q_fval(x,1))) { dec(w); return x; }
  dec(x);
  thr(w);
}
static NOINLINE usz mapPoint(B v0, bool end) {
  usz v = o2s(v0);
  B map = COMPS_CREF(sourceMap);
  if (q_N(map)) return v + end;
  return o2s(IGet(harr_ptr(map)[end], v));
}
B casrt_c2(B t, B w, B x) {
  if (LIKELY(q_fval(x,1))) { dec(w); return x; }
  B fullpath = COMPS_ACTIVE() && o2i(COMPS_CREF(kind))!=COMP_REPL? load_fullpath(COMPS_CREF(path), COMPS_CREF(name)) : bi_N;
  unwindCompiler();
  dec(x);
  if (isArr(w) && IA(w)==2) {
    B w0 = IGetU(w,0);
    if (q_f64(w0)) {
      B s = IGet(w,1);
      AFMT("\n");
      s = vm_fmtPoint(COMPS_CREF(src), s, fullpath, mapPoint(w0,0), mapPoint(w0,1));
      decG(w);
      thr(s);
    }
    if (isArr(w0) && RNK(w0)==1 && IA(w0)>=1) {
      B s = IGet(w,1); AFMT("\n");
      B w00 = IGetU(w0,0);
      s = vm_fmtPoint(COMPS_CREF(src), s, fullpath, mapPoint(w00,0), mapPoint(w00,1));
      decG(w);
      thr(s);
    }
    if (isArr(w0) && RNK(w0)==2 && IA(w0)>=2) {
      B s = IGet(w,1); AFMT("\n");
      SGetU(w0)
      s = vm_fmtPoint(COMPS_CREF(src), s, fullpath, mapPoint(GetU(w0,0),0), mapPoint(GetU(w0,1),1));
      decG(w);
      thr(s);
    }
  }
  thr(w);
}
B casrt_c1(B t, B x) {
  if (LIKELY(q_fval(x,1))) return x;
  casrt_c2(t, inc(x), x); UD;
}

B sys_c1(B t, B x);
B out_c1(B t, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("•Out 𝕩: 𝕩 must be a string");
  printsB(x); printf("\n");
  fflush(stdout);
  return x;
}
B show_c1(B t, B x) {
  #ifndef NO_SHOW
    #if FORMATTER
      B fmt = bqn_fmt(inc(x));
      printsB(fmt); dec(fmt);
    #else
      printI(x);
    #endif
    printf("\n");
    fflush(stdout);
  #endif
  return x;
}

NOINLINE B vfyStr(B x, char* name, char* arg) {
  if (!isStr(x)) thrF("%U: %U must be a string", name, arg);
  return x;
}

NOINLINE HArr* prep_state(B w, B path0, char* name) { // consumes w, returns ⟨path,name,args⟩
  if (!isArr(w) || RNK(w)!=1 || IA(w)>3) thrF("𝕨 %U 𝕩: 𝕨 must be a list with at most 3 items, but had shape %H", name, w);
  usz ia = IA(w); SGet(w)
  HArr_p r = m_harr0v(3); B c;
  r.a[0] = ia>0 && !q_cval(c=Get(w,0),0)? squeeze_chrOut(path_rel(path0,c,name))    : bi_N;
  r.a[1] = ia>1 && !q_cval(c=Get(w,1),0)? squeeze_chrOut(vfyStr(c,name,"Filename")) : bi_N;
  r.a[2] = ia>2? Get(w,2) : emptySVec();
  decG(w);
  return r.c;
}

B bqn_c1(B t, B x) {
  vfyStr(x, "•BQN", "𝕩");
  return rebqn_exec(x, defaultUnknownState(), *harr_ptr(nfn_objU(t)));
}

B bqn_c2(B t, B w, B x) {
  vfyStr(x, "•BQN", "𝕩");
  B* ref = harr_ptr(nfn_objU(t));
  return rebqn_exec(x, prep_state(w, ref[1], "•BQN"), ref[0]);
}

B cmp_c2(B t, B w, B x) {
  B r = m_i32(compare(w, x));
  dec(w); dec(x);
  return r;
}

B hash_c2(B t, B w, B x) {
  u64 secret[4]; make_secret(o2i64(w), secret);
  u64 rv = bqn_hash(x, secret);
  dec(x);
  i32* rp; B r = m_i32arrv(&rp, 2);
  rp[0] = (u32)(rv>>32);
  rp[1] = (u32)(rv    );
  return r;
}
B hash_c1(B t, B x) {
  u64 rv = bqn_hash(x, wy_secret);
  dec(x);
  i32* rp; B r = m_i32arrv(&rp, 2);
  rp[0] = (u32)(rv>>32);
  rp[1] = (u32)(rv    );
  return r;
}



STATIC_GLOBAL Body* rand_ns;
DEFINE_NFN rand_rangeDesc, rand_dealDesc, rand_subsetDesc;
#define RAND_START Scope* sc = c(NS,nfn_objU(t))->sc; \
                   u64 seed = sc->vars[0].u | sc->vars[1].u<<32;
#define RAND_END sc->vars[0].u = seed>>32; \
                 sc->vars[1].u = seed&0xFFFFFFFF;
B rand_range_c1(B t, B x) {
  i64 xv = o2i64(x);
  if (xv<0) thrM("(rand).Range 𝕩: 𝕩 cannot be negative");
  RAND_START;
  u64 rnd = wyrand(&seed);
  RAND_END;
  return xv? m_f64(wy2u0k(rnd, xv)) : m_f64(wy2u01(rnd));
}
B rand_range_c2(B t, B w, B x) {
  usz am = 1;
  i64 max = o2i64(x);
  if (isArr(w)) {
    if (RNK(w) > 1) thrM("𝕨 (rand).Range 𝕩: 𝕨 must be a valid shape");
    SGetU(w);
    usz wia = IA(w);
    bool bad=false, good=false;
    for (u64 i = 0; i < wia; i++) {
      usz c = o2s(GetU(w, i));
      bad|= MUL_ON(am, c);
      good|= c==0;
    }
    if (bad && !good) thrOOM();
  } else {
    am = o2s(w);
  }
  
  RAND_START;
  Arr* r;
  if (max<=1) {
    if (max==0) {
      f64* rp; r = m_f64arrp(&rp, am);
      PLAINLOOP for (usz i = 0; i < am; i++) rp[i] = wy2u01(wyrand(&seed));
    } else {
      if (max!=1) thrM("𝕨 (rand).Range 𝕩: 𝕩 cannot be negative");
      r = allZeroesFl(am);
    }
  } else if (max > (1ULL<<31)) {
    if (max >= 1LL<<53) thrM("𝕨 (rand).Range 𝕩: 𝕩 must be less than 2⋆53");
    f64* rp; r = m_f64arrp(&rp, am);
    PLAINLOOP for (usz i = 0; i < am; i++) rp[i] = wy2u0k(wyrand(&seed), max);
  } else {
    u8 t; usz u64am;
    
    if (max>128) {
      if (max>32768)   { u64am = (am+ 1)>>1; t=t_i32arr; }
      else             { u64am = (am+ 3)>>2; t=t_i16arr; }
    } else if (max!=2) { u64am = (am+ 7)>>3; t=t_i8arr;  }
    else               { u64am = (am+63)>>6; t=t_bitarr; }
    
    u64 aExact = t==t_bitarr? BIT_N(am)<<3 : am<<arrTypeWidthLog(t);
    u64 aFilled = u64am<<3;
    assert(aFilled >= aExact);
    r = m_arr(offsetof(TyArr,a) + aFilled, t, am);
    void* rp = tyarrv_ptr((TyArr*)r);
    if (max & (max-1)) { // not power of two
      if      (t==t_i32arr) PLAINLOOP for (usz i = 0; i < am; i++) ((i32*)rp)[i] = wy2u0k(wyrand(&seed), max);
      else if (t==t_i16arr) PLAINLOOP for (usz i = 0; i < am; i++) ((i16*)rp)[i] = wy2u0k(wyrand(&seed), max);
      else if (t==t_i8arr)  PLAINLOOP for (usz i = 0; i < am; i++) (( i8*)rp)[i] = wy2u0k(wyrand(&seed), max);
      else UD; // bitarr will be max==2, i.e. a power of two
    } else {
      u64 mask;
      if (t==t_bitarr) { mask = ~0L; goto end; }
      mask = max-1;
      mask|= mask<<32;
      if (t==t_i32arr) { goto end; } mask|= mask<<16;
      if (t==t_i16arr) { goto end; } mask|= mask<<8;
      
      end:;
      PLAINLOOP for (usz i = 0; i < u64am; i++) ((u64*)rp)[i] = wyrand(&seed) & mask;
    }
    FINISH_OVERALLOC(r, offsetof(TyArr,a) + aExact, offsetof(TyArr,a) + aFilled);
  }

  RAND_END;
  if (isArr(w)) {
    usz wia = IA(w);
    if (wia<2) {
      arr_rnk01(r, wia);
    } else {
      if (wia>UR_MAX) thrF("𝕨 (rand).Range 𝕩: Result rank too large (%s≡≢𝕨)", wia);
      usz* sh = arr_shAlloc(r, wia);
      SGetU(w);
      for (usz i = 0; i < wia; i++) sh[i] = o2sG(GetU(w, i));
    }
  } else {
    arr_shVec(r);
  }
  dec(w);
  return taga(r);
}

extern GLOBAL Arr* bitUD[3]; // from fns.c
extern GLOBAL B bit2x[2];
B intRange16(ux s, ux n);
B intRange32(ux s, ux n);
void intRange32Fill(i32* xp, ux s, ux n);

B rand_deal_c1(B t, B x) {
  i32 xi = o2i(x);
  if (RARE(xi<=1)) {
    if (xi<0) thrM("(rand).Deal 𝕩: 𝕩 cannot be negative");
    return taga(ptr_inc(bitUD[xi]));
  }

  RAND_START;
  B r;
  #define SHUF \
    for (usz i = 0; i < xi-1; i++) {           \
      usz j = wy2u0k(wyrand(&seed), xi-i) + i; \
      usz c=rp[j]; rp[j]=rp[i]; rp[i]=c;       \
    }
  if (xi == 2) {
    r = incG(bit2x[wyrand(&seed)&1]);
  } else if (LIKELY(xi <= 128)) {
    i8* rp; r = m_i8arrv(&rp, xi);
    NOUNROLL for (usz i = 0; i < xi; i++) rp[i] = i;
    SHUF
  } else if (LIKELY(xi <= 1<<15)) {
    r = intRange16(0, xi); i16* rp = i16arr_ptr(r);
    SHUF
  } else {
    if (xi <= 1<<19) {
      r = intRange32(0, xi); i32* rp = i32arr_ptr(r);
      SHUF
    } else {
      i32* rp; r = m_i32arrv(&rp, xi);
      // Initial split pass like a random radix sort
      // Don't count partition size exactly; instead, assume lengths
      // are within 1 and stop when a partition is full
      // Shuffle leftovers in at the end
      u64 n = xi;
      usz log2 = 64 - CLZ64(n-1);
      usz thr = 16;
      usz sd = log2<thr+8? log2-thr : 8;
      usz m = 1<<sd; // Number of partitions
      u64 mm = 0x0101010101010101ull * (m-1);
      TALLOC(usz, pos, 2*m) // Current and ending positions
      pos[0] = 0; pos[2*m-1] = n;
      PLAINLOOP for (usz p=1; p<m; p++) pos[2*p-1] = pos[2*p] = (n*p) >> sd;
      usz i = 0;
      while (1) {
        u64 r = wyrand(&seed) & mm;
        for (usz j = 0; j < 8; j++) {
          u8 k = r; r>>= 8;
          usz* pp = pos+2*k;
          usz p = pp[0];
          if (p == pp[1]) goto split_done;
          pp[0]++;
          rp[p] = i++;
        }
      }
      split_done:
      for (usz p=0, b=0, s=0; p<m; p++) {
        usz l = pos[2*p] - s;
        i32* dp = rp+b;
        i32* sp = rp+s;
        for (usz i = 0; i < l; i++) {
          usz j = wy2u0k(wyrand(&seed), l-i) + i;
          usz c=sp[j]; sp[j]=sp[i]; dp[i]=c;
        }
        s = pos[2*p+1];
        b+= l;
      }
      TFREE(pos)
      intRange32Fill(rp+i, i, n-i);
      for (; i < n; i++) {
        usz j = wy2u0k(wyrand(&seed), 1+i);
        usz c=rp[j]; rp[j]=rp[i]; rp[i]=c;
      }
    }
  }
  #undef SHUF
  RAND_END;
  return r;
}

B rand_deal_c2(B t, B w, B x) {
  i32 wi = o2i(w);
  i32 xi = o2i(x);
  if (RARE(xi<0)) thrM("𝕨 (rand).Deal 𝕩: 𝕩 cannot be negative");
  if (RARE(wi<0)) thrM("𝕨 (rand).Deal 𝕩: 𝕨 cannot be negative");
  if (wi==0) return emptyIVec();
  if (RARE(wi>xi)) thrM("𝕨 (rand).Deal 𝕩: 𝕨 cannot exceed 𝕩");
  if (wi==xi) return rand_deal_c1(t, x);
  B r;
  RAND_START;
  if (wi > xi/64) {
    // Dense shuffle
    TALLOC(i32,s,xi);
    for (i64 i = 0; i < xi; i++) s[i] = i;
    for (i64 i = 0; i < wi; i++) {
      i32 j = wy2u0k(wyrand(&seed), xi-i) + i;
      i32 c = s[j];
      s[j] = s[i];
      s[i] = c;
    }
    i32* rp; r = m_i32arrv(&rp, wi);
    memcpy(rp, s, wi*4);
    TFREE(s);
  } else {
    // Hash-based shuffle
    i32* rp; r = m_i32arrv(&rp, wi);
    i64 sz = 1;
    while (sz < wi*2) sz*= 2;
    TALLOC(i32, hash, 2*sz); i32* val = hash+1;
    for (i64 i = 0; i < 2*sz; i++) hash[i] = 0;
    for (i64 i = 0; i < wi; i++) rp[i] = i;
    u64 mask = 2*(sz-1);
    for (i64 i = 0; i < wi; i++) {
      u64 j = wy2u0k(wyrand(&seed), xi-i) + i;
      if (j<(u64)wi) {
        i32 c = rp[j];
        rp[j] = rp[i];
        rp[i] = c;
      } else {
        u64 p = 2*j;
        i32 prev = j;
        while (true) {
          p&= mask;
          i32 h = hash[p];
          if (h==0) { hash[p] = j; break; }
          if ((u64)h==j) { prev = val[p]; break; }
          p+= 2;
        }
        val[p] = rp[i];
        rp[i] = prev;
      }
    }
    TFREE(hash);
  }
  RAND_END;
  return r;
}

B ud_c1(B t, B x);
B slash_c1(B t, B x);
void filter_ne_i32(i32* dst, i32* src, usz len, usz sum, i32 val); // slash.c
B bit_indices(u64* xp, usz xia, ux s); // slash.c

B rand_subset_c2(B t, B w, B x) {
  i32 wi = o2i(w);
  i32 xi = o2i(x);
  if (RARE(wi<0)) thrM("𝕨 (rand).Subset 𝕩: 𝕨 cannot be negative");
  if (RARE(xi<0)) thrM("𝕨 (rand).Subset 𝕩: 𝕩 cannot be negative");
  if (RARE(wi>xi)) thrM("𝕨 (rand).Subset 𝕩: 𝕨 cannot exceed 𝕩");
  if (wi==0) return emptyIVec();
  if (wi==xi) return ud_c1(t, x); // Only one complete subset; will hang without this
  
  B r;
  RAND_START;
  if (wi > xi/8) {
    // Bit set (as bytes)
    i8* set; B s = m_i8arrv(&set, xi);
    bool invert = wi > xi/2;
    i32 wn = invert ? xi-wi : wi;
    for (i64 i = 0; i < xi; i++) set[i] = 0;
    for (i32 i = xi-wn; i < xi; i++) {
      i32 j = wy2u0k(wyrand(&seed), i+1);
      if (set[j]) j=i;
      set[j] = 1;
    }
    s = taga(cpyBitArr(s));
    if (invert) s = bit_negate(s);
    r = bit_indices(bitarr_ptr(s), xi, wi);
    decG(s);
  } else {
    // Sorted "hash" set
    u64 sh = 0;
    for (u64 xt=xi/4; xt>=(u64)wi; xt>>=1) sh++;
    u64 sz = ((xi-1)>>sh)+1 + wi;
    TALLOC(i32, hash, sz);
    FILL_TO(hash, el_i32, 0, x, sz);
    for (i32 i = xi-wi; i < xi; i++) {
      i32 j = wy2u0k(wyrand(&seed), i+1);
      u64 p = (u64)j >> sh;
      while (true) {
        i32 h = hash[p];
        if (LIKELY(j<h)) {
          hash[p]=j;
          while (RARE(h!=xi)) { p++; i32 ht=hash[p]; hash[p]=h; h=ht; }
          break;
        }
        if (h==j) { if (j==i) break; j=i; p=(u64)j>>sh; continue; }
        p++;
      }
    }
    i32* rp; r = m_i32arrv(&rp, wi);
    filter_ne_i32(rp, hash, sz, wi, xi);
    TFREE(hash);
    r = xi<=128? taga(cpyI8Arr(r)) : xi<=32768? taga(cpyI16Arr(r)) : r;
  }
  RAND_END;
  return r;
}

#if USE_VALGRIND
u64 vgRandSeed;
u64 vgRand64Range(u64 range) {
  return wy2u0k(wyrand(&vgRandSeed), range);
}
u64 vgRand64() {
  return wyrand(&vgRandSeed);
}
#endif

static NOINLINE void rand_init() {
  #if USE_VALGRIND
    vgRandSeed = nsTime();
  #endif
  rand_ns = m_nnsDesc("seed1", "seed2", "range", "deal", "subset");
  NSDesc* d = rand_ns->nsDesc;
  d->expGIDs[0] = d->expGIDs[1] = -1;
  rand_rangeDesc  = registerNFn(m_c8vec_0("(rand).Range"), rand_range_c1, rand_range_c2);
  rand_dealDesc   = registerNFn(m_c8vec_0("(rand).Deal"),   rand_deal_c1, rand_deal_c2);
  rand_subsetDesc = registerNFn(m_c8vec_0("(rand).Subset"),       c1_bad, rand_subset_c2);
}
B makeRand_c1(B t, B x) {
  if (!isF64(x)) thrM("•MakeRand 𝕩: 𝕩 must be a number");
  if (rand_ns==NULL) rand_init();
  B r = m_nns(rand_ns, r_uB(x.u>>32), r_uB(x.u&0xFFFFFFFF), m_nfn(rand_rangeDesc, bi_N), m_nfn(rand_dealDesc, bi_N), m_nfn(rand_subsetDesc, bi_N));
  Scope* sc = c(NS,r)->sc;
  for (i32 i = 2; i < 5; i++) nfn_swapObj(sc->vars[i], incG(r));
  return r;
}
INIT_GLOBAL u64 cfg_randSeed = U64_MAX; // set by main.c
STATIC_GLOBAL B randNS;
B getRandNS(void) {
  if (randNS.u == 0) {
    gc_add(randNS = c1G(bi_makeRand, m_f64(cfg_randSeed==U64_MAX? nsTime() : cfg_randSeed)));
  }
  return incG(randNS);
}
DEFINE_NFN bqnDesc, rebqnDesc, rebqnResDesc;
B rebqn_c1(B t, B x) {
  if (!isNsp(x)) thrM("•ReBQN 𝕩: Argument must be a namespace");
  B repl = ns_getC(x, "repl");
  B prim = ns_getC(x, "primitives");
  B sys = ns_getC(x, "system");
  B remap = ns_getC(x, "remap");
  i32 replVal = q_N(repl) || eqStr(repl,U"none")? 0 : eqStr(repl,U"strict")? 1 : eqStr(repl,U"loose")? 2 : 3;
  if (replVal==3) thrM("•ReBQN 𝕩: Invalid repl value");
  B scVal;
  B* ref = harr_ptr(nfn_objU(t));
  if (replVal==0) {
    scVal = bi_N;
  } else {
    Block* initBlock = bqn_comp(m_c8vec_0("\"(REPL initializer)\""), defaultUnknownState(), def_re, NULL, COMP_UNK, false, false);
    Scope* sc = m_scope(initBlock->bodies[0], NULL, 0, 0, NULL);
    scVal = tag(sc,OBJ_TAG);
    ptr_dec(initBlock);
  }
  HArr_p d = m_harr0v(re_max);
  d.a[re_mode] = m_i32(replVal);
  d.a[re_scope] = scVal;
  init_comp(d.a, harr_ptr(ref[0]), prim, sys, remap);
  decG(x);
  return m_nfn(rebqnResDesc, m_hvec2N(d.b, inc(ref[1])));
}
B repl_c2(B t, B w, B x) {
  return rerepl_exec(x, w, harr_ptr(nfn_objU(t)));
}
B repl_c1(B t, B x) {
  return repl_c2(t, emptyHVec(), x);
}

#if USE_SETJMP
GLOBAL B lastErrMsg;
B currentError_c1(B t, B x) {
  if (isNsp(x)) thrM("•CurrentError 𝕩: Namespace 𝕩 is reserved");
  dec(x);
  if (q_N(lastErrMsg)) thrM("•CurrentError 𝕩: Not currently within any ⎊");
  return inc(lastErrMsg);
}
#else
B currentError_c1(B t, B x) { thrM("•CurrentError 𝕩: No errors as error catching has been disabled"); }
#endif

STATIC_GLOBAL Body* hashmap_ns;
DEFINE_NFN hashmap_getDesc, hashmap_hasDesc, hashmap_setDesc, hashmap_deleteDesc, hashmap_countDesc, hashmap_keysDesc, hashmap_valuesDesc;
// Hash object handling defined in search.c
extern B hashmap_build(B keys, usz n);
extern B hashmap_lookup(B* vars, B w, B x);
extern void hashmap_set(B* vars, B w, B x);
extern void hashmap_delete(B* vars, B x);
extern usz hashmap_count(B hash);
extern B hashmap_keys_or_vals(B* vars, usz which);
#define VARS c(NS,nfn_objU(t))->sc->vars
B hashmap_get_c1(B t, B x     ) { return hashmap_lookup(VARS, bi_N, x); }
B hashmap_get_c2(B t, B w, B x) { return hashmap_lookup(VARS, w,    x); }
B hashmap_set_c2(B t, B w, B x) { hashmap_set(VARS, w, x); return inc(nfn_objU(t)); }
B hashmap_delete_c1(B t, B x  ) { hashmap_delete(VARS, x); return inc(nfn_objU(t)); }
B hashmap_has_c1(B t, B x) {
  B l = hashmap_lookup(VARS, bi_noVar, x);
  if (q_beq(l, bi_noVar)) return m_f64(0);
  dec(l); return m_f64(1);
}
B hashmap_count_c1(B t, B x) { dec(x); return m_usz(hashmap_count(VARS[2])); }
B hashmap_keys_c1  (B t, B x) { dec(x); return inc(hashmap_keys_or_vals(VARS, 0)); }
B hashmap_values_c1(B t, B x) { dec(x); return inc(hashmap_keys_or_vals(VARS, 1)); }
#undef VARS
static NOINLINE void hashmap_init() {
  hashmap_ns = m_nnsDesc("keylist", "vallist", "hash", "get", "has", "set", "delete", "count", "keys", "values");
  NSDesc* d = hashmap_ns->nsDesc;
  for (usz i = 0; i < 3; i++) d->expGIDs[i] = -1;
  hashmap_getDesc    = registerNFn(m_c8vec_0("(hashmap).Get"),    hashmap_get_c1,    hashmap_get_c2);
  hashmap_hasDesc    = registerNFn(m_c8vec_0("(hashmap).Has"),    hashmap_has_c1,    c2_bad);
  hashmap_setDesc    = registerNFn(m_c8vec_0("(hashmap).Set"),    c1_bad,            hashmap_set_c2);
  hashmap_deleteDesc = registerNFn(m_c8vec_0("(hashmap).Delete"), hashmap_delete_c1, c2_bad);
  hashmap_countDesc  = registerNFn(m_c8vec_0("(hashmap).Count"),  hashmap_count_c1,  c2_bad);
  hashmap_keysDesc   = registerNFn(m_c8vec_0("(hashmap).Keys"),   hashmap_keys_c1,   c2_bad);
  hashmap_valuesDesc = registerNFn(m_c8vec_0("(hashmap).Values"), hashmap_values_c1, c2_bad);
}
B hashMap_c2(B t, B w, B x) {
  if (!isArr(w) || RNK(w)!=1 || !isArr(x) || RNK(x)!=1) thrF("𝕨 •HashMap 𝕩: Arguments must be lists (%H≡≢𝕨, %H≡≢𝕩)", w, x);
  usz n = IA(w);
  if (n != IA(x)) thrF("𝕨 •HashMap 𝕩: 𝕨 and 𝕩 must have the same length (%s≡≠𝕨, %s≡≠𝕩)", n, IA(x));
  if (hashmap_ns==NULL) hashmap_init();
  w = taga(toHArr(w)); x = taga(toHArr(x));
  B h = hashmap_build(w, n);
  B ns = m_nns(hashmap_ns, w, x, h, m_nfn(hashmap_getDesc, bi_N), m_nfn(hashmap_hasDesc, bi_N), m_nfn(hashmap_setDesc, bi_N), m_nfn(hashmap_deleteDesc, bi_N), m_nfn(hashmap_countDesc, bi_N), m_nfn(hashmap_keysDesc, bi_N), m_nfn(hashmap_valuesDesc, bi_N));
  Scope* sc = c(NS,ns)->sc;
  for (usz i = 3; i < 10; i++) nfn_swapObj(sc->vars[i], incG(ns));
  return ns;
}

DEFINE_NFN fileAtDesc;
B fileAt_c1(B d, B x) {
  return path_rel(nfn_objU(d), x, "•file.At");
}
B fileAt_c2(B d, B w, B x) {
  B r = path_rel(vfyStr(w,"•file.At","𝕨"), x, "•file.At");
  dec(w);
  return r;
}
DEFINE_NFN fCharsDesc;
B fchars_c1(B d, B x) {
  return path_chars(path_rel(nfn_objU(d), x, "•file.Chars"));
}
B fchars_c2(B d, B w, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("𝕨 •file.Chars 𝕩: 𝕩 must be a list of characters");
  B p = path_rel(nfn_objU(d), w, "•file.Chars");
  path_wChars(incG(p), x);
  decG(x);
  return p;
}
DEFINE_NFN fBytesDesc;
B fbytes_c1(B d, B x) {
  TyArr* tf = path_bytes(path_rel(nfn_objU(d), x, "•file.Bytes"));
  assert(tf->type == t_i8arr && reusable(taga(tf)));
  tf->type = t_c8arr;
  return taga(tf);
}
B fbytes_c2(B d, B w, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("𝕨 •file.Bytes 𝕩: 𝕩 must be a list");
  B p = path_rel(nfn_objU(d), w, "•file.Bytes");
  path_wBytes(incG(p), x);
  decG(x);
  return p;
}
DEFINE_NFN fLinesDesc;
B flines_c1(B d, B x) {
  return path_lines(path_rel(nfn_objU(d), x, "•file.Lines"));
}
B flines_c2(B d, B w, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("𝕨 •file.Lines 𝕩: 𝕩 must be a list");
  B s = emptyCVec();
  usz ia = IA(x);
  SGet(x)
  for (u64 i = 0; i < ia; i++) {
    B l = Get(x, i);
    if (isAtm(l) || RNK(l)!=1) thrM("𝕨 •file.Lines 𝕩: Elements of 𝕩 must be lists of characters");
    s = vec_join(s, l);
    //if (windows) s = vec_add(s, m_c32('\r')); TODO figure out whether or not this is a thing that should be done
    s = vec_addN(s, m_c32('\n'));
  }
  decG(x);
  B p = path_rel(nfn_objU(d), w, "•file.Lines");
  path_wChars(incG(p), s);
  decG(s);
  return p;
}
DEFINE_NFN importDesc;



B import_c2(B d, B w, B x) {
  B* o = harr_ptr(nfn_objU(d));
  B path = path_abs(path_rel(o[0], x, "•Import"));
  B re = o[1];
  return bqn_execFileRe(path, w, re);
}

B import_c1(B d, B x) {
  B* o = harr_ptr(nfn_objU(d));
  B path = path_abs(path_rel(o[0], x, "•Import"));
  B re = o[1];
  B map = IGetU(re, re_map);
  
  B tag_none    = tagu64(100000000, C32_TAG);
  B tag_running = tagu64(100000001, C32_TAG);
  B prevVal = c2(ns_getC(map, "get"), tag_none, incG(path));
  if (q_beq(prevVal, tag_running)) thrF("•Import 𝕩: cyclic import of \"%R\"", path);
  if (!q_beq(prevVal, tag_none)) {
    // print_fmt("cached: %R @ %i/%i\n", path, prevIdx, IA(importKeyList));
    decG(path);
    return prevVal;
  }
  
  B nsSet = ns_getC(map, "set");
  decG(c2(nsSet, incG(path), tag_running));
  if (CATCH) {
    decG(c1(ns_getC(map, "delete"), incG(path)));
    rethrow();
  }
  
  B r = bqn_execFileRe(incG(path), emptySVec(), re);
  popCatch();
  
  decG(c2(nsSet, path, inc(r))); // path finally consumed
  
  return r;
}


DEFINE_NFN fTypeDesc, fCreatedDesc, fAccessedDesc, fModifiedDesc, fSizeDesc, fExistsDesc, fListDesc, fMapBytesDesc, createdirDesc, realpathDesc, renameDesc, removeDesc;

B list_c1(B d, B x) {
  return path_list(path_rel(nfn_objU(d), x, "•file.List"));
}
B createdir_c1(B d, B x) {
  B p = path_rel(nfn_objU(d), x, "•file.CreateDir");
  if (dir_create(p)) return p;
  thrM("•file.CreateDir 𝕩: Failed to create directory");
}
B realpath_c1(B d, B x) {
  return path_abs(path_rel(nfn_objU(d), x, "•file.RealPath"));
}

B rename_c2(B d, B w, B x) {
  d = nfn_objU(d);
  B p = path_rel(d, w, "•file.Rename");
  if (path_rename(path_rel(d, x, "•file.Rename"), p)) return p;
  thrM("𝕨 •file.Rename 𝕩: Failed to rename file");
}

B remove_c1(B d, B x) {
  if (path_remove(path_rel(nfn_objU(d), x, "•file.Remove"))) return m_i32(1);
  thrM("•file.Remove 𝕩: Failed to remove file");
}

B ftype_c1(B d, B x) {
  char ty = path_type(path_rel(nfn_objU(d), x, "•file.Type"));
  if (ty==0) thrM("•file.Type 𝕩: Error while accessing file");
  return m_c32(ty);
}

B fcreated_c1 (B d, B x) { return path_info(path_rel(nfn_objU(d), x, "•file.Created"), 0); }
B faccessed_c1(B d, B x) { return path_info(path_rel(nfn_objU(d), x, "•file.Accessed"), 1); }
B fmodified_c1(B d, B x) { return path_info(path_rel(nfn_objU(d), x, "•file.Modified"), 2); }
B fsize_c1    (B d, B x) { return path_info(path_rel(nfn_objU(d), x, "•file.Size"), 3); }

B fexists_c1(B d, B x) {
  char ty = path_type(path_rel(nfn_objU(d), x, "•file.Exists"));
  return m_f64(ty!=0);
}

B fName_c1(B t, B x) {
  if (!isStr(x)) thrM("•file.Name 𝕩: Argument must be a string");
  return path_name(x);
}
B fParent_c1(B t, B x) {
  if (!isStr(x)) thrM("•file.Parent 𝕩: Argument must be a string");
  return path_parent(x);
}

B mapBytes_c1(B d, B x) {
  return mmap_file(path_rel(nfn_objU(d), x, "•file.MapBytes"));
}

B unixTime_c1(B t, B x) {
  dec(x);
  return m_f64(time(NULL));
}
B monoTime_c1(B t, B x) {
  dec(x);
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return m_f64(ts.tv_sec + ts.tv_nsec*1e-9);
}
B delay_c1(B t, B x) {
  f64 sf = o2f(x);
  if (sf<0 || sf>1ULL<<63) thrF("•Delay 𝕩: Bad argument: %f", sf);
  struct timespec ts,ts0;
  u64 s = (u64)sf;
  ts.tv_sec = (u64)sf;
  ts.tv_nsec = (u64)((sf-s)*1e9);
  clock_gettime(CLOCK_MONOTONIC, &ts0);
  nanosleep(&ts, &ts);
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return m_f64(ts.tv_sec-ts0.tv_sec+(ts.tv_nsec-ts0.tv_nsec)*1e-9);
}
B exit_c1(B t, B x) {
  #if HEAP_VERIFY
    printf("(heapverify doesn't run on •Exit)\n");
  #endif
  bqn_exit(q_i32(x)? o2i(x) : 0);
}
B getLine_c1(B t, B x) {
  dec(x);
  char* ln = NULL;
  size_t gl = 0;
  i64 read = getline(&ln, &gl, stdin);
  if (read<=0 || ln[0]==0) {
    if (ln) free(ln);
    return m_c32(0);
  }
  u64 len = strlen(ln);
  if (len && ln[len-1]=='\n') len--;
  if (len && ln[len-1]=='\r') len--;
  B r = utf8Decode(ln, len);
  free(ln);
  return r;
}

B fromUtf8_c1(B t, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("•FromUTF8 𝕩: 𝕩 must be a character or number list");
  usz ia = IA(x);
  TALLOC(char, chrs, ia);
  SGetU(x)
  for (u64 i = 0; i < ia; i++) {
    B c = GetU(x,i);
    if (isC32(c)) {
      u32 v = o2cG(c);
      if (v>=256) thrF("•FromUTF8 𝕩: 𝕩 contained a character with codepoint %i", v);
      chrs[i] = v;
    } else {
      i32 v = o2i(c);
      if (v<=-128 | v>=256) thrF("•FromUTF8 𝕩: 𝕩 contained the number %i", v);
      chrs[i] = v&0xff;
    }
  }
  B r = utf8Decode(chrs, ia);
  decG(x);
  TFREE(chrs);
  return r;
}

B toUtf8_c1(B t, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("•ToUTF8 𝕩: 𝕩 must be a character or number list");
  u64 len = utf8lenB(x);
  u8* rp; B r = m_c8arrv(&rp, len);
  toUTF8(x, (char*)rp);
  decG(x);
  return r;
}


#if __has_include(<spawn.h>) && __has_include(<fcntl.h>) && __has_include(<sys/wait.h>) && __has_include(<sys/poll.h>) && !WASM
#define HAS_SH 1
#include <spawn.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <poll.h>
#if !defined(environ)
extern char** environ;
#endif
typedef struct pollfd pollfd;
void shClose(int fd) { if (close(fd)) fatal("bad file descriptor close"); }

// #define shDbg(...) printf(__VA_ARGS__); fflush(stdout)
#define shDbg(...)

static i32 sh_core(bool raw, bool verbatim, B x, usz xia, B inObj, u64 iLen, B* s_outp, B* s_errp) {
  (void)verbatim;
  // allocate args
  TALLOC(char*, argv, xia+1);
  SGetU(x)
  for (u64 i = 0; i < xia; i++) {
    B c = GetU(x, i);
    if (isAtm(c) || RNK(c)!=1) thrM("•SH: 𝕩 must be a list of strings");
    u64 len = utf8lenB(c); // incl. checking that it's all characters
    if (indexOfOne(c, m_c32(0)) != IA(c)) thrM("•SH: 𝕩 must not contain null characters");
    TALLOC(char, cstr, len+1);
    toUTF8(c, cstr);
    cstr[len] = 0;
    argv[i] = cstr;
  }
  argv[xia] = NULL;
  
  // create pipes
  int p_in[2];
  int p_out[2];
  int p_err[2];
  if (pipe(p_in) || pipe(p_out) || pipe(p_err)) thrM("•SH: Failed to create process: Couldn't create pipes"); // TODO these pipes will easily leak
  shDbg("pipes: %d %d %d %d %d %d\n", p_in[0], p_in[1], p_out[0], p_out[1], p_err[0], p_err[1]);
  fcntl(p_in[1], F_SETFL, O_NONBLOCK); // make our side of pipes never block because we're working on multiple
  fcntl(p_out[0], F_SETFL, O_NONBLOCK);
  fcntl(p_err[0], F_SETFL, O_NONBLOCK);
  
  posix_spawn_file_actions_t a; posix_spawn_file_actions_init(&a);
  // bind the other ends of pipes to the ones in the new process, and close the originals afterwards
  posix_spawn_file_actions_adddup2(&a, p_in [0],  STDIN_FILENO); posix_spawn_file_actions_addclose(&a, p_in [0]); posix_spawn_file_actions_addclose(&a, p_in [1]);
  posix_spawn_file_actions_adddup2(&a, p_out[1], STDOUT_FILENO); posix_spawn_file_actions_addclose(&a, p_out[0]); posix_spawn_file_actions_addclose(&a, p_out[1]);
  posix_spawn_file_actions_adddup2(&a, p_err[1], STDERR_FILENO); posix_spawn_file_actions_addclose(&a, p_err[0]); posix_spawn_file_actions_addclose(&a, p_err[1]);
  
  // spawn the actual process
  pid_t pid;
  if(posix_spawnp(&pid, argv[0], &a, NULL, argv, environ) != 0) thrF("•SH: Failed to create process: %S", strerror(errno));
  posix_spawn_file_actions_destroy(&a); // used now
  shClose(p_in[0]); // close the useless pipes on this side
  shClose(p_out[1]);
  shClose(p_err[1]);
  
  // free args
  for (u64 i = 0; i < xia; i++) TFREE(argv[i]);
  TFREE(argv);
  
  // allocate stdin
  u64 iOff = 0;
  char* iBuf;
  CharBuf iBufRaw;
  if (iLen>0) {
    if (raw) {
      iBufRaw = get_chars(inObj);
      iBuf = iBufRaw.data;
    } else {
      iBuf = TALLOCP(char, iLen);
      toUTF8(inObj, iBuf);
    }
  } else iBuf = "";
  #define FREE_INPUT do { if (iLen>0) { if (raw) free_chars(iBufRaw); else TFREE(iBuf); } } while(0)
  
  bool iDone = false;
  // allocate output buffer
  B s_out = emptyCVec();
  B s_err = emptyCVec();
  
  // polling mess
  const u64 bufsz = 1024;
  u8* oBuf;
  B oBufObj = m_c8arrv(&oBuf, bufsz);
  usz* oBufIA = &a(oBufObj)->ia;
  
  pollfd ps[3];
  i32 plen = 0;
  i32 err_i, out_i, in_i;
  ps[err_i = plen++] = (pollfd){.fd=p_err[0], .events=POLLIN};
  ps[out_i = plen++] = (pollfd){.fd=p_out[0], .events=POLLIN};
  ps[in_i  = plen++] = (pollfd){.fd=p_in[1], .events=POLLOUT};
  
  while (poll(&ps[0], plen - iDone, -1) > 0) {
    shDbg("next poll; revents: out:%d err:%d in:%d\n", ps[0].revents, ps[1].revents, ps[2].revents);
    bool any = false;
    if (ps[out_i].revents & POLLIN) while(true) { i64 len = read(p_out[0], &oBuf[0], bufsz); shDbg("read stdout "N64d"\n",len); if(len<=0) break; else any=true; *oBufIA = len; s_out = vec_join(s_out, incG(oBufObj)); }
    if (ps[err_i].revents & POLLIN) while(true) { i64 len = read(p_err[0], &oBuf[0], bufsz); shDbg("read stderr "N64d"\n",len); if(len<=0) break; else any=true; *oBufIA = len; s_err = vec_join(s_err, incG(oBufObj)); }
    if (!iDone && ps[in_i].revents & POLLOUT) {
      shDbg("writing "N64u"\n", iLen-iOff);
      ssize_t ww = write(p_in[1], iBuf+iOff, iLen-iOff);
      shDbg("written %zd/"N64u"\n", ww, iLen-iOff);
      if (ww >= 0) {
        iOff+= ww;
        if (iOff==iLen) { iDone=true; shClose(p_in[1]); FREE_INPUT; shDbg("writing done\n"); }
        any = true;
      }
    }
    #ifdef __CYGWIN__
    if (!any) { shDbg("no events despite poll returning; end\n"); break; }
    #else
    (void)any;
    #endif
    if (ps[out_i].revents & POLLHUP  &&  ps[err_i].revents & POLLHUP) { shDbg("HUP end\n"); break; }
  }
  
  // free output buffer
  assert(reusable(oBufObj));
  #if VERIFY_TAIL
  *oBufIA = bufsz;
  #endif
  mm_free(v(oBufObj));
  // free our ends of pipes
  if (!iDone) { shClose(p_in[1]); FREE_INPUT; shDbg("only got to write "N64u"/"N64u"\n", iOff, iLen); }
  shClose(p_out[0]);
  shClose(p_err[0]);
  
  int status;
  waitpid(pid, &status, 0);
  
  *s_outp = s_out;
  *s_errp = s_err;
  return WIFEXITED(status)?   WEXITSTATUS(status)
       : WIFSIGNALED(status)? WTERMSIG(status)+128
       : -1;
}
#elif defined(_WIN32) || defined(_WIN64)
#define HAS_SH 1
#include "windows/winError.h"
#include "windows/utf16.h"
#include "windows/sh.h"

static i32 sh_core(bool raw, bool verbatim, B x, usz xia, B inObj, u64 iLen, B* s_outp, B* s_errp) {
  // prepare command line
  if (verbatim && xia!=2) thrM("•SH: 𝕩 must be ⟨program, argString⟩ in verbatim mode");
  bool viaCmdExe = false;
  WCHAR* appName = NULL;
  TSALLOC(WCHAR, cmdLine, 8);
#define FREE_CMD do { TSFREE(cmdLine); if (appName) { TFREE(appName); } } while(0)
  SGetU(x)
  for (u64 i = 0; i < xia; i++) {
    B c = GetU(x, i);
    if (isAtm(c) || RNK(c)!=1) { FREE_CMD; thrM("•SH: 𝕩 must be a list of strings"); }
    u64 argLen = utf16lenB(c); // incl. checking that it's all characters
    if (indexOfOne(c, m_c32(0)) != IA(c)) { FREE_CMD; thrM("•SH: 𝕩 must not contain null characters"); }
    TALLOC(WCHAR, arg, argLen+1);
    toUTF16(c, arg);
    arg[argLen] = 0;

    if (i == 0) {
      // the program name
      bool bareName = !winHasPathSep(arg);
      if (bareName && argLen > 0 && arg[argLen-1] == L'.') { argLen--; }
      if (argLen==0) { FREE_CMD; TFREE(arg); thrM("•SH: Program name must not be empty"); }
      if (NULL!=wcschr(arg, L'\"')) { FREE_CMD; TFREE(arg); thrM("•SH: Program name must not contain quotes"); }
      if (arg[argLen-1] == L'\\') { FREE_CMD; TFREE(arg); thrM("•SH: Program name must not end with a backslash"); }
      if (arg[argLen-1] == L' ') { FREE_CMD; TFREE(arg); thrM("•SH: Program name must not end with a space"); }
      if (arg[argLen-1] == L'.') { FREE_CMD; TFREE(arg); thrM("•SH: Program name must not end with a dot"); }

      if (bareName) {
        // if the program name is a bare name (without any path separators), we need to search for it in the PATH
        // if the program name has no extension, append .exe
        // the trailing dot would still be recognized by wcsrchr, which is the intended behavior
        const WCHAR* ext = (NULL==wcsrchr(arg, L'.')) ? L".exe" : L"";
        WCHAR* prog = winResolveNameInPath(arg, argLen, ext);
        TFREE(arg);
        if (prog==NULL) { TSFREE(cmdLine); thrF("•SH: Failed to resolve program \"%R\"", c); }
        // from now on, `arg` points to the resolved program path
        arg = prog;
        argLen = wcslen(prog);
      }

      if (winIsBatchFile(arg, argLen)) {
        viaCmdExe = !verbatim;
        // appName should be NULL
      } else {
        appName = winWstrDup(arg, argLen);
      }

      if (viaCmdExe) {
        // invoke cmd.exe with sane defaults:
        // "<system directory>\cmd.exe" /d /e:on /v:off /s /c ""<program>" args ..."
        // /d     - skips AutoRun commands
        // /e:on  - enables command extensions
        // /v:off - disables delayed variable expansion, allowing args to contain `!`
        // /s /c  - strip the outermost pair of quotes
        WCHAR customCmdLine[] = L"\\cmd.exe\" /d /e:on /v:off /s /c \"";
        u64 customCmdLineLen = sizeof(customCmdLine) / sizeof(WCHAR) - 1;

        WCHAR* sysDir = winGetSystemDirectory();
        if (sysDir == NULL) { FREE_CMD; TFREE(arg); thrF("•SH: Failed to get system directory"); }
        TSADD(cmdLine, L'\"');
        TSADDA(cmdLine, sysDir, wcslen(sysDir));
        TSADDA(cmdLine, customCmdLine, customCmdLineLen);
        free(sysDir);
      }

      TSADD(cmdLine, L'\"');
      TSADDA(cmdLine, arg, argLen);
      TSADD(cmdLine, L'\"');
    } else {
      TSADD(cmdLine, L' ');

      if (verbatim) {
        TSADDA(cmdLine, arg, argLen);
      } else {
        // https://learn.microsoft.com/en-gb/archive/blogs/twistylittlepassagesallalike/everyone-quotes-command-line-arguments-the-wrong-way
        u64 backslashes = 0;
        // quote if empty string, or contains whitespace or quotes
        bool quote = argLen==0 || NULL!=wcspbrk(arg, L" \t\n\v\f\r\"") || (viaCmdExe && NULL!=wcspbrk(arg, L"<>&|()[]{}^=;%!'+,`~"));
        if (quote) { TSADD(cmdLine, L'\"'); }
        for (u64 j = 0; j < argLen; ++j) {
          WCHAR x = arg[j];
          if (x==L'\\') {
            // count consecutive backslashes
            backslashes += 1;
          } else {
            if (x==L'\"') {
              // every backslash before a quote needs to be escaped
              for (u64 k = 0; k < backslashes; ++k) { TSADD(cmdLine, L'\\'); }
              TSADD(cmdLine, viaCmdExe ? L'\"' : L'\\'); // escape quote
            }
            backslashes = 0;
          }
          TSADD(cmdLine, x);
        }
        if (quote) {
          // escape trailing backslashes before the closing quote
          for (u64 k = 0; k < backslashes; ++k) { TSADD(cmdLine, L'\\'); }
          TSADD(cmdLine, L'\"');
        }
      }
    }

    TFREE(arg);
  }
  if (viaCmdExe) { TSADD(cmdLine, L'\"'); } // close the command string
  TSADD(cmdLine, L'\0');

  if (viaCmdExe) {
    WCHAR* loc = wcspbrk(cmdLine, L"%\n\r");
    if (loc != NULL) {
      u32 n = *loc;
      FREE_CMD;
      thrF("•SH: Batch command line must not contain @+%ui due to cmd.exe restrictions", n);
    }
  }

  // allocate stdin
  char* iBuf;
  CharBuf iBufRaw;
  if (iLen>0) {
    if (raw) {
      iBufRaw = get_chars(inObj);
      iBuf = iBufRaw.data;
    } else {
      iBuf = TALLOCP(char, iLen);
      toUTF8(inObj, iBuf);
    }
  } else iBuf = "";

  // run command
  DWORD code = -1;
  u64 oLen = 0; char* oBuf;
  u64 eLen = 0; char* eBuf;
  DWORD dwResult = winCmd(appName, cmdLine, iLen, iBuf, &code, &oLen, &oBuf, &eLen, &eBuf);
  if (iLen>0) { if (raw) free_chars(iBufRaw); else TFREE(iBuf); }  // FREE_INPUT
  FREE_CMD;
#undef FREE_CMD
  if (dwResult != ERROR_SUCCESS) {
    thrF("•SH: Failed to run command: %S", winErrorEx(dwResult));
  }

  // prepare output
  u8* op; *s_outp = m_c8arrv(&op, oLen);
  u8* ep; *s_errp = m_c8arrv(&ep, eLen);
  if (oBuf!=NULL) { memcpy(op, oBuf, oLen*sizeof(char)); free(oBuf); }
  if (eBuf!=NULL) { memcpy(ep, eBuf, eLen*sizeof(char)); free(eBuf); }
  return (i32)code;
}
#else
#if FOR_BUILD
  #if __ANDROID__
    #error "<spawn.h> or other related includes for posix_spawnp are missing for the 'make for-build' build. If building within termux, use `pkg install libandroid-spawn && make for-build lf=-landroid-spawn && make lf=-landroid-spawn`"
  #else
    #error "<spawn.h> or other related includes for posix_spawnp are missing for the 'make for-build' build"
  #endif
#endif

#define HAS_SH 0
#endif

#if HAS_SH
  B sh_c2(B t, B w, B x) {
    // parse options
    B inObj = bi_N;
    bool raw = false;
    bool verbatim = false; // for windows
    if (!q_N(w)) {
      if (!isNsp(w)) thrM("•SH: 𝕨 must be a namespace");
      inObj = ns_getC(w, "stdin");
      if (!q_N(inObj) && !isArr(inObj)) thrM("•SH: Invalid stdin value");
      B rawObj = ns_getC(w, "raw");
      if (!q_N(rawObj)) raw = o2b(rawObj);
      #ifdef _WIN32
      B verbatimObj = ns_getC(w, "verbatim");
      if (!q_N(verbatimObj)) verbatim = o2b(verbatimObj);
      #endif
    }
    u64 iLen = q_N(inObj)? 0 : (raw? IA(inObj) : utf8lenB(inObj));
    
    if (isAtm(x) || RNK(x)>1) thrM("•SH: 𝕩 must be a list of strings");
    usz xia = IA(x);
    if (xia==0) thrM("•SH: 𝕩 must have at least one item");
    
    B s_out, s_err;
    i32 code = sh_core(raw, verbatim, x, xia, inObj, iLen, &s_out, &s_err);
    
    dec(w); decG(x);
    B s_outObj; B s_outRaw = toC8Any(s_out);
    B s_errObj; B s_errRaw = toC8Any(s_err);
    if (raw) {
      s_outObj = s_outRaw;
      s_errObj = s_errRaw;
    } else {
      s_outObj = utf8Decode((char*)c8any_ptr(s_outRaw), IA(s_outRaw)); decG(s_outRaw);
      s_errObj = utf8Decode((char*)c8any_ptr(s_errRaw), IA(s_errRaw)); decG(s_errRaw);
    }
    return m_hvec3N(m_i32(code), s_outObj, s_errObj);
  }
#else
  B sh_c2(B t, B w, B x) { thrM("•SH: CBQN was compiled without <spawn.h>"); }
#endif
B sh_c1(B t, B x) { return sh_c2(t, bi_N, x); }



#if __has_include(<termios.h>)
#include<termios.h>
#include <fcntl.h>
B tRawMode_c1(B t, B x) {
  struct termios term;
  tcgetattr(STDIN_FILENO, &term);
  if (o2b(x)) term.c_lflag&= ~(ICANON | ECHO);
  else term.c_lflag|= ICANON | ECHO;
  tcsetattr(STDIN_FILENO, TCSAFLUSH, &term);
  return x;
}
B tCharN_c1(B t, B x) {
  dec(x);
  fcntl(0, F_SETFL, O_NONBLOCK);
  int n = fgetc(stdin);
  fcntl(0, F_SETFL, 0);
  return n>=0? m_c32(n) : m_f64(0);
}
#elif defined(_WIN32) || defined(_WIN64)
#include <conio.h>
B tRawMode_c1(B t, B x) {
  HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
  DWORD dwMode;
  GetConsoleMode(hIn, &dwMode);
  if (o2b(x)) dwMode&= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
  else dwMode|= ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT;
  SetConsoleMode(hIn, dwMode);
  return x;
}
B tCharN_c1(B t, B x) {
  dec(x);
  if (_kbhit()) {
    int n = _getch();
    return n>=0? m_c32(n) : m_f64(0);
  } else {
    return m_f64(0);
  }
}
#else
B tRawMode_c1(B t, B x) { thrM("•term.RawMode 𝕩: •term.RawMode not available"); }
B tCharN_c1(B t, B x) { thrM("•term.CharN 𝕩: •term.CharN not available"); }
#endif

B tCharB_c1(B t, B x) {
  dec(x);
  int n = fgetc(stdin);
  return n>=0? m_c32(n) : m_f64(0);
}
B tFlush_c1(B t, B x) {
  fflush(stdout);
  fflush(stderr);
  return x;
}
B tOutRaw_c1(B t, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("•term.OutRaw 𝕩: 𝕩 must be a list");
  file_wBytes(stdout, "stdout", x);
  return x;
}
B tErrRaw_c1(B t, B x) {
  if (isAtm(x) || RNK(x)!=1) thrM("•term.ErrRaw 𝕩: 𝕩 must be a list");
  file_wBytes(stderr, "stderr", x);
  return x;
}

STATIC_GLOBAL B termNS;
B getTermNS(void) {
  if (termNS.u == 0) {
    #define F(X) incG(bi_##X),
    Body* d = m_nnsDesc("flush", "rawmode", "charb", "charn", "outraw", "errraw");
    termNS =  m_nns(d,F(tFlush)F(tRawMode)F(tCharB)F(tCharN)F(tOutRaw)F(tErrRaw));
    #undef F
    gc_add(termNS);
  }
  return incG(termNS);
}

static bool name_isUpper(u32 c) { return (c>='A' & c<='Z') || (c>=U'À' && c<=U'Þ'); }
B slash_c2(B, B, B);
B ne_c2(B, B, B);
static NOINLINE B name_normalize(B x) { // consumes
  usz ia = IA(x); SGetU(x)
  for (ux i = 0; i < ia; i++) {
    u32 c0 = o2cG(GetU(x, i));
    if (name_isUpper(c0) || c0=='_') {
      Arr* xa = cpyC32Arr(incG(x));
      u32* xp = c32arrv_ptr((TyArr*) xa);
      while (i < ia) {
        u32 c = xp[i];
        xp[i] = name_isUpper(c) && c!=U'×'? c+32 : c;
        i++;
      }
      return C2(slash, C2(ne, x, m_c32('_')), taga(xa));
    }
  }
  return x;
}

B nKeys_c1(B t, B x) {
  if (!isNsp(x)) thrM("•ns.Keys 𝕩: 𝕩 must be a namespace");
  NSDesc* desc = c(NS,x)->desc;
  ux am = desc->varAm;
  ux eam = 0;
  PLAINLOOP for (ux i = 0; i < am; i++) if (desc->expGIDs[i]!=-1) eam++;
  HArr_p r = m_harr0v(eam);
  ux ri = 0;
  for (ux i = 0; i < am; i++) {
    i32 c = desc->expGIDs[i];
    if (c!=-1) r.a[ri++] = incG(gid2str(c));
  }
  decG(x);
  return r.b;
}
B nGet_c2(B t, B w, B x) {
  if (!isNsp(w)) thrM("𝕨 •ns.Get 𝕩: 𝕨 must be a namespace");
  x = name_normalize(vfyStr(x, "•ns.Get", "𝕩"));
  B r = ns_getNU(w, x, true);
  decG(w); decG(x);
  return inc(r);
}
B nHas_c2(B t, B w, B x) {
  if (!isNsp(w)) thrM("𝕨 •ns.Has 𝕩: 𝕨 must be a namespace");
  x = name_normalize(vfyStr(x, "•ns.Has", "𝕩"));
  B r = ns_getNU(w, x, false);
  decG(w); decG(x);
  return m_i32(!q_N(r));
}
STATIC_GLOBAL B nsNS;
B getNsNS(void) {
  if (nsNS.u == 0) {
    #define F(X) incG(bi_##X),
    Body* d = m_nnsDesc("get", "has", "keys");
    nsNS =    m_nns(d,F(nGet)F(nHas)F(nKeys));
    #undef F
    gc_add(nsNS);
  }
  return incG(nsNS);
}

B getInternalNS(void);
B getMathNS(void);
B getBitNS(void);
B getSysFFI(B path, bool namespace);
B bitcast_im(Md1D* d, B x);

STATIC_GLOBAL Body* file_nsGen;

#if FFI || FOR_BUILD
#define FFIOPT 1
#else
#define FFIOPT 0
#endif
#if !NATIVE_COMPILER
#define NATIVE_COMPILER 0
#endif

#define OPTIONAL_0(...)
#define OPTIONAL_1(...) __VA_ARGS__
#define OPTIONAL_VAL(COND) JOIN0(OPTIONAL_,COND)



#define FOR_CONSTANT_SYSVALS(F) \
  F(1, "out", U"•Out", out) \
  F(1, "show", U"•Show", show) \
  F(1, "exit", U"•Exit", exit) \
  F(1, "getline", U"•GetLine", getLine) \
  F(1, "type", U"•Type", type) \
  F(HAS_SH, "sh", U"•SH", sh) \
  F(1, "decompose", U"•Decompose", decp) \
  F(1, "while", U"•_while_", while) \
  F(1, "cmp", U"•Cmp", cmp) \
  F(1, "unixtime", U"•UnixTime", unixTime) \
  F(1, "monotime", U"•MonoTime", monoTime) \
  F(1, "timed", U"•_timed", timed) \
  F(1, "delay", U"•Delay", delay) \
  F(1, "hash", U"•Hash", hash) \
  F(1, "repr", U"•Repr", repr) \
  F(1, "parsefloat", U"•ParseFloat", parseFloat) \
  F(1, "fmt", U"•Fmt", fmt) \
  F(1, "glyph", U"•Glyph", glyph) \
  F(1, "makerand", U"•MakeRand", makeRand) \
  F(1, "fromutf8", U"•FromUTF8", fromUtf8) \
  F(1, "toutf8", U"•ToUTF8", toUtf8) \
  F(1, "currenterror", U"•CurrentError", currentError) \
  F(1, "hashmap", U"•HashMap", hashMap) \
  OPTIONAL_VAL(DEBUG)(F(0, "testsysval2", U"•TestSysval2", testsysval2)) // end of FOR_CONSTANT_SYSVALS

#define FOR_COMPUTED_SYSVALS(F) \
  F(1, math, U"•math") \
  F(1, rand, U"•rand") \
  F(1, term, U"•term") \
  F(1, bit, U"•bit") \
  F(1, primitives, U"•primitives") \
  F(1, internal, U"•internal") \
  F(1, fchars, U"•FChars") \
  F(1, fbytes, U"•FBytes") \
  F(1, flines, U"•FLines") \
  F(1, import, U"•Import") \
  F(FFIOPT, ffi, U"•FFI") \
  F(FFIOPT, foreign, U"•foreign") \
  F(1, name, U"•name") \
  F(1, path, U"•path") \
  F(1, wdpath, U"•wdpath") \
  F(1, file, U"•file") \
  F(1, state, U"•state") \
  F(1, args, U"•args") \
  F(1, listsys, U"•listsys") \
  F(NATIVE_COMPILER, compobj, U"•CompObj") \
  F(1, ns, U"•ns") \
  F(1, platform, U"•platform") \
  F(1, bqn, U"•BQN") \
  F(1, rebqn, U"•ReBQN") \
  OPTIONAL_VAL(DEBUG)(F(0, testsysval1, U"•TestSysval1")) // end of FOR_COMPUTED_SYSVALS

enum ComputedSys {
  #define F(ON, NAME, FMT) sys_##NAME,
  FOR_COMPUTED_SYSVALS(F)
  #undef F
  #define F(ON, NAME, FMT, BUILTIN) sys_##BUILTIN,
  FOR_CONSTANT_SYSVALS(F)
  #undef F
  sys_COUNT,
  sys_undefStart,
};

static char* const dsv_strs[] = {
  #define F(ON, NAME, FMT) #NAME,
  FOR_COMPUTED_SYSVALS(F)
  #undef F
  #define F(ON, NAME, FMT, BUILTIN) NAME,
  FOR_CONSTANT_SYSVALS(F)
  #undef F
};

B indexOf_c2(B t, B w, B x);
STATIC_GLOBAL bool fileInit;


B invalidFn_c1 (B     t,      B x) { thrM("Using an invalid function"); }
B invalidFn_c2 (B     t, B w, B x) { thrM("Using an invalid function"); }
B invalidMd1_c1(Md1D* d,      B x) { thrM("Using an invalid 1-modifier"); }
B invalidMd1_c2(Md1D* d, B w, B x) { thrM("Using an invalid 1-modifier"); }
B invalidMd2_c1(Md2D* d,      B x) { thrM("Using an invalid 2-modifier"); }
B invalidMd2_c2(Md2D* d, B w, B x) { thrM("Using an invalid 2-modifier"); }

static NOINLINE void initSysDesc() {
  if (fileInit) return;
  fileInit = true;
  file_nsGen = m_nnsDesc("path","at","list","bytes","chars","lines","type","created","accessed","modified","size","exists","name","parent","mapbytes","createdir","realpath","rename","remove");
  fCharsDesc   = registerNFn(m_c8vec_0("(file).Chars"), fchars_c1, fchars_c2);
  fileAtDesc   = registerNFn(m_c8vec_0("(file).At"), fileAt_c1, fileAt_c2);
  fLinesDesc   = registerNFn(m_c8vec_0("(file).Lines"), flines_c1, flines_c2);
  fBytesDesc   = registerNFn(m_c8vec_0("(file).Bytes"), fbytes_c1, fbytes_c2);
  fListDesc    = registerNFn(m_c8vec_0("(file).List"), list_c1, c2_bad);
  fTypeDesc    = registerNFn(m_c8vec_0("(file).Type"), ftype_c1, c2_bad);
  fCreatedDesc = registerNFn(m_c8vec_0("(file).Created"),  fcreated_c1, c2_bad);
  fModifiedDesc= registerNFn(m_c8vec_0("(file).Modified"), fmodified_c1, c2_bad);
  fAccessedDesc= registerNFn(m_c8vec_0("(file).Accessed"), faccessed_c1, c2_bad);
  fSizeDesc    = registerNFn(m_c8vec_0("(file).Size"), fsize_c1, c2_bad);
  createdirDesc= registerNFn(m_c8vec_0("(file).CreateDir"), createdir_c1, c2_bad);
  realpathDesc = registerNFn(m_c8vec_0("(file).RealPath"), realpath_c1, c2_bad);
  renameDesc   = registerNFn(m_c8vec_0("(file).Rename"), c1_bad, rename_c2);
  removeDesc   = registerNFn(m_c8vec_0("(file).Remove"), remove_c1, c2_bad);
  fMapBytesDesc= registerNFn(m_c8vec_0("(file).MapBytes"), mapBytes_c1, c2_bad);
  fExistsDesc  = registerNFn(m_c8vec_0("(file).Exists"), fexists_c1, c2_bad);
  importDesc   = registerNFn(m_c32vec_0(U"•Import"), import_c1, import_c2);
}

#if HAS_VERSION
extern char* const cbqn_versionString;
#endif

STATIC_GLOBAL B platformNS;
static B getPlatformNS(void) {
  if (platformNS.u == 0) {
    
    #if defined(_WIN32) || defined(_WIN64)
      char* os = "windows";
    #elif __ANDROID__
      char* os = "android";
    #elif __linux__
      char* os = "linux";
    #elif __FreeBSD__
      char* os = "freebsd";
    #elif __OpenBSD__
      char* os = "openbsd";
    #elif __APPLE__ || __MACH__
      char* os = "darwin";
    #elif __unix || __unix__
      char* os = "unix";
    #else
      char* os = "unknown";
    #endif
    
    #if __x86_64__
      char* arch = "x86-64";
    #elif __i386__
      char* arch = "x86";
    #elif __aarch64__
      char* arch = "aarch64";
    #elif __arm__
      char* arch = "aarch32";
    #elif __riscv
      char* arch = "riscv" STR1(__riscv_xlen);
    #else
      char* arch = "unknown";
    #endif
    
    #if WASM
      char* env = "wasm";
    #else
      char* env = "native";
    #endif
    
    #if HAS_VERSION
      char* cbqn_ver = cbqn_versionString;
    #else
      char* cbqn_ver = "unknown";
    #endif
    
    platformNS = m_nns(m_nnsDesc("os","environment","cpu","bqn"),
      m_c8vec_0(os),
      m_c8vec_0(env),
      m_nns(m_nnsDesc("arch"), m_c8vec_0(arch)),
      m_nns(m_nnsDesc("impl","implversion"), m_c8vec_0("CBQN"), m_c8vec_0(cbqn_ver)),
    );
    #undef F
    gc_add(platformNS);
  }
  return incG(platformNS);
}


static u32 sys_id(B v) { assert(isVar(v)); return (u32)v.u; }
B sys_c1(B t, B x) {
  assert(isArr(x));
  B tmp[2]; comps_getSysvals(tmp);
  B curr_ns = tmp[0]; ux curr_n = IA(curr_ns);
  B curr_vs = tmp[1]; SGetU(curr_vs)
  B idxs = C2(indexOf, incG(curr_ns), incG(x)); SGetU(idxs)
  
  B path0 = COMPS_CREF(path);
  B name = COMPS_CREF(name);
  B args = COMPS_CREF(args);
  
  #define CACHED(F) F(fileNS)F(path)F(wdpath)F(bqn)F(rebqn)F(re_path)
  #define CACHE_OBJ(NAME, COMP) ({ if (q_z(NAME)) NAME = (COMP); NAME; })
  #define F(X) B X = bi_z;
  CACHED(F)
  #undef F
  
  #define REQ_PATH CACHE_OBJ(path, q_N(path0)? bi_N : path_abs(incG(path0)))
  
  M_HARR(r, IA(x))
  for (ux i = 0; i < IA(x); i++) {
    i32 ci = o2iG(GetU(idxs,i));
    if (ci >= curr_n) thrF("Unknown system function •%R", IGetU(x,i));
    B c = GetU(curr_vs,ci);
    B cr;
    if (!isVar(c)) {
      cr = inc(c);
    } else switch (sys_id(c)) {
      case sys_math: cr = getMathNS(); break;
      case sys_rand: cr = getRandNS(); break;
      case sys_term: cr = getTermNS(); break;
      case sys_bit: cr = getBitNS(); break;
      case sys_primitives: cr = comps_getPrimitives(); break;
      case sys_internal: cr = getInternalNS(); break; // 
      case sys_fchars:  initSysDesc(); cr = m_nfn(fCharsDesc,  inc(REQ_PATH)); break;
      case sys_fbytes:  initSysDesc(); cr = m_nfn(fBytesDesc,  inc(REQ_PATH)); break;
      case sys_flines:  initSysDesc(); cr = m_nfn(fLinesDesc,  inc(REQ_PATH)); break;
      case sys_import:  initSysDesc(); cr = m_nfn(importDesc,  m_hvec2N(inc(REQ_PATH), incG(COMPS_CREF(re)))); break;
      case sys_ffi: case sys_foreign: cr = getSysFFI(REQ_PATH, sys_id(c)==sys_foreign); break;
      case sys_name: if (q_N(name))  thrM("No name present for •name"); cr = inc(name); break;
      case sys_path: if (q_N(path0)) thrM("No path present for •path"); cr = inc(REQ_PATH); break;
      case sys_wdpath: cr = inc(CACHE_OBJ(wdpath, path_withTrailingSlash(path_abs(m_c8vec_0("."))))); break;
      case sys_file: {
        #define F(X) m_nfn(X##Desc, inc(path))
        cr = incG(CACHE_OBJ(fileNS, ({
          initSysDesc();
          REQ_PATH;
          m_nns(file_nsGen, q_N(path)? m_c32(0) : inc(path), F(fileAt), F(fList), F(fBytes), F(fChars), F(fLines), F(fType), F(fCreated), F(fAccessed), F(fModified), F(fSize), F(fExists), inc(bi_fName), inc(bi_fParent), F(fMapBytes), F(createdir), F(realpath), F(rename), F(remove));
        })));
        #undef F
        break;
      }
      case sys_state: {
        if (q_N(args)) thrM("No arguments present for •state");
        if (q_N(name)) thrM("No name present for •state");
        if (q_N(path0)) thrM("No path present for •state");
        cr = m_hvec3N(inc(REQ_PATH), inc(name), inc(args));
        break;
      }
      case sys_args: {
        if (q_N(args)) thrM("No arguments present for •args");
        cr = inc(args);
        break;
      }
      case sys_listsys: {
        cr = emptyHVec(); SGet(curr_ns); B cv;
        for (ux i = 0; i < curr_n; i++) {
          if (!isVar(cv = GetU(curr_vs,i)) || sys_id(cv) < sys_COUNT) {
            cr = vec_addN(cr, Get(curr_ns, i));
          }
        }
        break;
      }
      case sys_compobj: cr = incG(bi_compObj); break;
      case sys_ns: cr = getNsNS(); break;
      case sys_platform: cr = getPlatformNS(); break;
      case sys_bqn: case sys_rebqn: {
        B ref = incG(CACHE_OBJ(re_path, m_hvec2N(incG(COMPS_CREF(re)), inc(REQ_PATH))));
        if (sys_id(c)==sys_bqn) cr = incG(CACHE_OBJ(bqn,   m_nfn(bqnDesc,   ref)));
        else                    cr = incG(CACHE_OBJ(rebqn, m_nfn(rebqnDesc, ref)));
        break;
      }
      default: {
        u32 cu = sys_id(c) - sys_undefStart;
        if (cu >= sys_COUNT) thrM("Bad dynamically-loaded system value");
        thrF("System value •%U is not available in this CBQN build", dsv_strs[ci]);
      }
    }
    HARR_ADD(r, i, cr);
  }
  #undef REQ_PATH
  #undef REQ_NAME
  #define F(X) dec(X);
  CACHED(F)
  #undef F
  #undef CACHED
  decG(idxs);
  return HARR_FCD(r, x);
}

INIT_GLOBAL u32* const dsv_text[] = {
  #define F(ON, NAME, FMT) OPTIONAL_VAL(ON)(FMT,)
  FOR_COMPUTED_SYSVALS(F)
  #undef F
  #define F(ON, NAME, FMT, BUILTIN) OPTIONAL_VAL(ON)(FMT,)
  FOR_CONSTANT_SYSVALS(F)
  #undef F
  U"•bit._add",U"•bit._and",U"•bit._cast",U"•bit._mul",U"•bit._neg",U"•bit._not",U"•bit._or",U"•bit._sub",U"•bit._xor",
  
  U"•file.Accessed",U"•file.At",U"•file.Bytes",U"•file.Chars",U"•file.Created",U"•file.CreateDir",U"•file.Exists",U"•file.Lines",U"•file.List",
  U"•file.MapBytes",U"•file.Modified",U"•file.Name",U"•file.Parent",U"•file.path",U"•file.RealPath",U"•file.Remove",U"•file.Rename",U"•file.Size",U"•file.Type",
  U"•foreign.Function",U"•foreign.null",U"•foreign.Pointer",U"•foreign.ReadBytesTo0",U"•foreign.ReadCharsTo0",U"•foreign.Sizeof",U"•foreign.Value",
  
  U"•internal.ClearRefs",U"•internal.DeepSqueeze",U"•internal.EEqual",U"•internal.ElType",U"•internal.GC",U"•internal.HasFill",U"•internal.HeapDump",
  U"•internal.HeapStats",U"•internal.Indistinguishable",U"•internal.Info",U"•internal.IsPure",U"•internal.Keep",U"•internal.ListVariations",U"•internal.NativePrint",U"•internal.ObjFlags",
  U"•internal.PureKeep",U"•internal.PureShow",U"•internal.Refc",U"•internal.Squeeze",U"•internal.Temp",U"•internal.Type",U"•internal.Unshare",U"•internal.Validate",U"•internal.Variation",U"•internal.WithFill",U"•internal.XOpt",
  
  U"•math.Acos",U"•math.Acosh",U"•math.Asin",U"•math.Asinh",U"•math.Atan",U"•math.Atan2",U"•math.Atanh",U"•math.Cbrt",U"•math.Comb",U"•math.Cos",U"•math.Cosh",
  U"•math.Erf",U"•math.ErfC",U"•math.Expm1",U"•math.Fact",U"•math.GCD",U"•math.Hypot",U"•math.LCM",U"•math.Log10",U"•math.Log1p",U"•math.Log2",U"•math.LogFact",
  U"•math.Sin",U"•math.Sinh",U"•math.Sum",U"•math.Tan",U"•math.Tanh",
  
  U"•ns.Get",U"•ns.Has",U"•ns.Keys",
  U"•platform.bqn.impl",U"•platform.bqn.implVersion",U"•platform.cpu.arch",U"•platform.environment",U"•platform.os",
  
  U"•rand.Deal",U"•rand.Range",U"•rand.Subset",
  U"•term.CharB",U"•term.CharN",U"•term.ErrRaw",U"•term.Flush",U"•term.OutRaw",U"•term.RawMode",
  NULL
};

GLOBAL B def_sysNames, def_sysVals;
void sysfn_init(void) {
  HArr_p dsv_ns0 = m_harrUv(sys_COUNT);
  def_sysNames = gc_add(dsv_ns0.b);
  for (usz i = 0; i < sys_COUNT; i++) dsv_ns0.a[i] = m_c8vec_0(dsv_strs[i]);
  NOGC_E;
  
  HArr_p dsv_vs0 = m_harrUv(sys_COUNT);
  def_sysVals = gc_add(dsv_vs0.b);
  #if DEBUG
  B bi_testsysval2 = bi_N;
  #endif
  #define F(ON, NAME, FMT, BUILTIN) dsv_vs0.a[sys_##BUILTIN] = ON? inc(bi_##BUILTIN) : tagu64(sys_undefStart + sys_##BUILTIN, VAR_TAG);
  FOR_CONSTANT_SYSVALS(F)
  #undef F
  #define F(ON, NAME, FMT) dsv_vs0.a[sys_##NAME] = tagu64(sys_##NAME + (ON? 0 : sys_undefStart), VAR_TAG);
  FOR_COMPUTED_SYSVALS(F)
  #undef F
  NOGC_E;
  
  #if USE_SETJMP
  lastErrMsg = bi_N;
  gc_add_ref(&lastErrMsg);
  #endif
  gc_add_ref(&thrownMsg);
  
  bqnDesc   = registerNFn(m_c32vec_0(U"•BQN"), bqn_c1, bqn_c2);
  rebqnDesc = registerNFn(m_c32vec_0(U"•ReBQN"), rebqn_c1, c2_bad);
  rebqnResDesc = registerNFn(m_c8vec_0("(REPL)"), repl_c1, repl_c2);
}
void sysfnPost_init(void) {
  c(BMd1,bi_bitcast)->im = bitcast_im;
}
