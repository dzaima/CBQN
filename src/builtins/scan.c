// Scan (`)
// Empty 𝕩, and length 1 if no 𝕨: return 𝕩
// Generic argument:
//   Constant: copy
//   ⊢ identity, ⊣ reshape 𝕨 or first cell
// Boolean argument, stride 1:
//   + AVX2 expansion (SHOULD have better generic, add SSE, NEON)
//   ∨⌈ ∧×⌊ search+copy, then memset (COULD vectorize search)
//   ≠ SWAR/SIMD shifts, CLMUL, VPCLMUL (SHOULD add NEON polynomial mul)
//   < SWAR
//   =≤≥>- in terms of ≠<∨∧+ with adjustments
// Numeric argument, stride 1:
//   ⌈⌊ Scalar, SIMD in log(vector width) steps
//     Check in 6-vector blocks to quickly write result if constant
//   + Overflow-checked scalar or AVX2
//   Ad-hoc boolean-valued handling for ≠∨
// Higher-rank arithmetic:
//   Boolean ≠∨∧ and synonyms: SWAR; ⌊⌈+: SIMD with shuffle/permute
//     Stride <word/vector: power-of-two (times stride) shifts
//       COULD vectorize small-stride boolean scans
//       ≠, divisor of 64: CLMUL
//     Stride 1 to 2 words: result in register instead of re-reading
//     Read and write at same alignment unless stride is large
//     Large-stride cases auto-vectorize (except + overflow check)
//     Overflow check for +, widen and retry on failure
//   =` as ≠`⌾¬
//   SHOULD optimize high-rank dyadic scan for recognized operands
//   Other arithmetic, non-tiny cells: apply operand cell-wise

// Scan with rank (`˘ or `⎉k)
// SHOULD optimize dyadic scan with rank
// Empty 𝕩, length 1, ⊢: return 𝕩
// Boolean operand, cell size 1:
//   ≠∨∧⊣ (and synonyms), rows <64: SWAR, SIMD
//     Power of two row size: autovectorized
//     COULD have dedicated SIMD for CPU widths, little improvement
//     COULD get unaligned row boundaries in 4x groups with &
//   ≠∨∧⊣ medium rows (upper bound varies, <320): SIMD
//     Generate boundary masks with index tracking and shifts
//     Scan within words, propagate carries stopping at masks
//   ≠ small and medium rows uses power-of-two shifts
//     COULD try CLMUL
//   ≠∨∧⊣ large rows: per-row loops
//     ∨∧: word-at-a-time search
//     ≠: rank-1 scans and boundary corrections
//     ⊣: branchless boundary plus fixed-size loop
//   + scan in blocks, correct with mask, ⌊`, subtract
//   = as ≠`⌾¬, - as (2×⊣`)-+`
// SHOULD optimize non-boolean scan with rank

#include "core.h"
#include "utils/mut.h"
#include "builtins.h"
#include <math.h>
#define F64_MIN -INFINITY
#define F64_MAX  INFINITY

#define CASE_N_AND case n_and: case n_mul: case n_floor
#define CASE_N_OR  case n_or:              case n_ceil

#if !USE_VALGRIND
static u64 vg_rand(u64 x) { return x; }
#endif

B shape_c1(B, B);
B slash_c1(B, B);
B shape_c2(B, B, B);
B fne_c1(B, B);
B add_c2(B, B, B);
B sub_c2(B, B, B);
B mul_c2(B, B, B);

#if SINGELI
  extern uint64_t* const si_spaced_masks;
  #define get_spaced_mask(i) si_spaced_masks[i-1]
  #define SINGELI_FILE scan
  #include "utils/includeSingeli.h"
#endif


B scan_ne(B x, u64 p, u64 ia) { // consumes x
  u64* xp = bitany_ptr(x);
  u64* rp; B r=m_bitarrc(&rp,x);
#if SINGELI
  si_scan_ne(p, xp, rp, BIT_N(ia));
  #if USE_VALGRIND
  if (ia&63) rp[ia>>6] = vg_def_u64(rp[ia>>6]);
  #endif
#else
  for (usz i = 0; i < BIT_N(ia); i++) {
    u64 c = xp[i];
    u64 r = c ^ (c<<1);
    r^= r<< 2; r^= r<< 4; r^= r<<8;
    r^= r<<16; r^= r<<32; r^=    p;
    rp[i] = r;
    p = -(r>>63); // repeat sign bit
  }
#endif
  decG(x); return r;
}
B scan_eq(B x, u64 ia) { // consumes x
  B r = scan_ne(x, 0, ia);
  u64* rp = bitarr_ptr(r);
  for (usz i = 0; i < BIT_N(ia); i++) rp[i] ^= 0xAAAAAAAAAAAAAAAA;
  return r;
}

static B scan_or(B x, u64 ia) { // consumes x
  u64* xp = bitany_ptr(x);
  u64* rp; B r=m_bitarrc(&rp,x);
  usz n=BIT_N(ia); u64 xi; usz i=0;
  while (i<n) if ((xi= vg_rand(xp[i]))!=0) { rp[i] = -(xi&-xi)  ; i++; while(i<n) rp[i++] = ~0LL; break; } else rp[i++]=0;
  decG(x); return FL_SET(r, fl_asc|fl_squoze);
}
static B scan_and(B x, u64 ia) { // consumes x
  u64* xp = bitany_ptr(x);
  u64* rp; B r=m_bitarrc(&rp,x);
  usz n=BIT_N(ia); u64 xi; usz i=0;
  while (i<n) if ((xi=~vg_rand(xp[i]))!=0) { rp[i] =  (xi&-xi)-1; i++; while(i<n) rp[i++] =  0  ; break; } else rp[i++]=~0LL;
  decG(x); return FL_SET(r, fl_dsc|fl_squoze);
}

B bit_indices(u64* xp, usz xia, ux s); // slash.c
B scan_add_bool(B x, u64 ia) { // consumes x
  u64* xp = bitany_ptr(x);
  u64 xs = bit_sum(xp, ia);
  if (xs<=1) return xs==0? x : scan_or(x, ia);
  B r;
  u8 re = xs<=I8_MAX? el_i8 : xs<=I16_MAX? el_i16 : xs<=I32_MAX? el_i32 : el_f64;
  if (xs < ia/128) {
    void* rp = m_tyarrc(&r, elWidth(re), x, el2t(re));
    B ones = bit_indices(xp, ia, xs);
    usz ri = 0;
    FillRangeFn fill = FILL_GET(re); SGetU(ones)
    for (ux i = 0; i < xs; i++) {
      usz e = o2sG(GetU(ones, i));
      fill(rp, ri, m_usz(i), e-ri);
      ri = e;
    }
    if (ri<ia) fill(rp, ri, m_usz(xs), ia-ri);
    decG(ones);
  } else {
    void* rp = m_tyarrc(&r, elWidth(re), x, el2t(re));
    #define SUM_BITWISE(T) { T c=0; for (usz i=0; i<ia; i++) { c+= bitp_get(xp,i); ((T*)rp)[i]=c; } }
    #if SINGELI
      #define SUM(W,T) si_bcs##W(xp, rp, ia);
    #else
      #define SUM(W,T) SUM_BITWISE(T)
    #endif
    #define CASE(W) case el_i##W: SUM(W, i##W) break;
    switch (re) { default:UD;
      CASE(8) CASE(16) CASE(32) case el_f64: SUM_BITWISE(f64) break;
    }
    #undef CASE
    #undef SUM
    #undef SUM_BITWISE
  }
  decG(x);
  return FL_SET(r, fl_asc|fl_squoze);
}

// min/max-scan
#if SINGELI
  #define MINMAX_SCAN(T,NAME,C,I) si_scan_##NAME##_init_##T(xp, rp, ia, I);
#else
  #define MINMAX_SCAN(T,NAME,C,I) T c=I; for (usz i=0; i<ia; i++) { if (xp[i] C c)c=xp[i]; rp[i]=c; }
#endif
#define MM_CASE(T,N,C,I) \
  case el_##T : { T* xp=T##any_ptr(x); T* rp; r=m_##T##arrc(&rp, x); MINMAX_SCAN(T,N,C,I); break; }
#define MINMAX(NAME,C,INIT,BIT,ORD) \
  B r; switch (xe) { default:UD;           \
    case el_bit: return scan_##BIT(x, ia); \
    MM_CASE(i8 ,NAME,C,I8_##INIT )         \
    MM_CASE(i16,NAME,C,I16_##INIT)         \
    MM_CASE(i32,NAME,C,I32_##INIT)         \
    MM_CASE(f64,NAME,C,F64_##INIT)         \
  }                                        \
  decG(x); return FL_SET(r, fl_##ORD);
B scan_min_num(B x, u8 xe, u64 ia) { MINMAX(min,<,MAX,and,dsc) }
B scan_max_num(B x, u8 xe, u64 ia) { MINMAX(max,>,MIN,or ,asc) }
#undef MINMAX
// Initialized: try to convert 𝕨 to type of 𝕩
// (could do better for out-of-range floats)
#define MM2_ICASE(T,N,C,I) \
  case el_##T : { \
    if (wv!=(T)wv) { if (wv C 0) { r=C2(shape,m_f64(ia),w); break; } else wv=I; } \
    T* xp=T##any_ptr(x); T* rp; r=m_##T##arrc(&rp, x); MINMAX_SCAN(T,N,C,wv); \
  break; }
#define MINMAX2(NAME,C,INIT,BIT,BI,ORD) \
  i32 wv; if (!q_i32o(&wv,w)) { x=taga(cpyF64Arr(x)); xe=el_f64; } \
  B r; switch (xe) { default:UD;           \
    case el_bit: if (wv C BI) r=C2(shape,m_f64(ia),w); else return scan_##BIT(x, ia); break; \
    MM2_ICASE(i8 ,NAME,C,I8_##INIT )       \
    MM2_ICASE(i16,NAME,C,I16_##INIT)       \
    MM_CASE(i32,NAME,C,wv)                 \
    MM_CASE(f64,NAME,C,o2fG(w))            \
  }                                        \
  decG(x); return FL_SET(r, fl_##ORD);
SHOULD_INLINE B scan2_min_num(B w, B x, u8 xe, usz ia) { MINMAX2(min,<,MAX,and,1,dsc) }
SHOULD_INLINE B scan2_max_num(B w, B x, u8 xe, usz ia) { MINMAX2(max,>,MIN,or ,0,asc) }
#undef MINMAX2
#undef MM_CASE
#undef MM_CASE2
#undef MINMAX_SCAN

static B scan_lt(B x, u64 p, usz ia) {
  u64* xp = bitany_ptr(x);
  u64* rp; B r=m_bitarrc(&rp,x); usz n=BIT_N(ia);
  u64 m = 0x5555555555555555;
  for (usz i=0; i<n; i++) {
    u64 x = xp[i];
    u64 u = -(p>>63) &~ (x+1);
    u64 c = ((x<<1) | m) - x;
    rp[i] = p = x & (m ^ c ^ u);
  }
  decG(x); return r;
}

static B scan_plus(f64 r0, B x, u8 xe, usz ia) {
  assert(xe!=el_bit && elNum(xe));
  B r; void* rp = m_tyarrc(&r, xe==el_f64? sizeof(f64) : sizeof(i32), x, xe==el_f64? t_f64arr : t_i32arr);
  #if SINGELI
    i32 r0i;
    switch(xe) { default:UD;
      case el_i8:  { if (!q_fi32o(&r0i,r0) || si_scan_plus_i8_i32 (i8any_ptr(x),  r0i, rp, ia)!=ia) goto cs_i8_f64;  decG(x); return r; }
      case el_i16: { if (!q_fi32o(&r0i,r0) || si_scan_plus_i16_i32(i16any_ptr(x), r0i, rp, ia)!=ia) goto cs_i16_f64; decG(x); return r; }
      case el_i32: { if (!q_fi32o(&r0i,r0) || si_scan_plus_i32_i32(i32any_ptr(x), r0i, rp, ia)!=ia) goto cs_i32_f64; decG(x); return r; }
      case el_f64: { f64* xp=f64any_ptr(x); f64 c=r0; for (usz i=0; i<ia; i++) { c+= xp[i];  ((f64*)rp)[i]=c; } decG(x); return r; }
    }
    cs_i8_f64: { x=taga(cpyI16Arr(x)); goto cs_i16_f64; }
    cs_i16_f64: { decG(r); f64* rp; r = m_f64arrc(&rp, x); si_scan_plus_i16_f64(i16any_ptr(x), r0, rp, ia); decG(x); return r; }
    cs_i32_f64: { decG(r); f64* rp; r = m_f64arrc(&rp, x); si_scan_plus_i32_f64(i32any_ptr(x), r0, rp, ia); decG(x); return r; }
  #else
    if (xe==el_i8  && q_fi32(r0)) { i8*  xp=i8any_ptr (x); i32 c=r0; for (usz i=0; i<ia; i++) { if (ADD_ON(c,xp[i])) goto base; ((i32*)rp)[i]=c; } decG(x); return r; }
    if (xe==el_i16 && q_fi32(r0)) { i16* xp=i16any_ptr(x); i32 c=r0; for (usz i=0; i<ia; i++) { if (ADD_ON(c,xp[i])) goto base; ((i32*)rp)[i]=c; } decG(x); return r; }
    if (xe==el_i32 && q_fi32(r0)) { i32* xp=i32any_ptr(x); i32 c=r0; for (usz i=0; i<ia; i++) { if (ADD_ON(c,xp[i])) goto base; ((i32*)rp)[i]=c; } decG(x); return r; }
    if (xe==el_f64) {   res_float:; f64* xp=f64any_ptr(x); f64 c=r0; for (usz i=0; i<ia; i++) { c+= xp[i];                      ((f64*)rp)[i]=c; } decG(x); return r; }
    base:;
    decG(r);
    f64* rp2; r = m_f64arrc(&rp2, x); rp = rp2;
    x = toF64Any(x);
    goto res_float;
  #endif
}

static B scan_c1_const(B f, B x, usz ia, u8 xe) {
  MAKE_MUT_INIT_COPYFILL(rm, ia, el_orSelf(xe, f), x); MUTG_INIT(rm);
  usz csz = arr_csz(x);
  mut_copyG(rm, 0, x, 0, csz);
  mut_fillG(rm, csz, f, ia-csz);
  return mut_fcd(rm, x);
}
static B scan_c2_const(B f, B x, usz ia) {
  Arr* ra = arr_shCopy(reshape_one(ia, inc(f)), x);
  B xf = getFillR(x);
  decG(x);
  return withFill(taga(ra), xf);
}

extern B scan_arith(B f, B w, B x, usz* xsh); // from cells.c
B scan_c1(Md1D* d, B x) { B f = d->f;
  if (isAtm(x)) { unit: thrM("𝔽`𝕩: 𝕩 cannot have rank 0"); }
  usz ia = IA(x); if (ia <= 1) { if (ia==1 && RNK(x)==0) goto unit; return x; }
  usz n = *SH(x); if (n  <= 1) return x;
  u8 xe = TI(x,elType);
  if (RARE(!isFun(f))) return scan_c1_const(errMd(f), x, ia, xe);
  if (RTID(f) != RTID_NONE) {
    u8 rtid = RTID(f);
    if (rtid==n_rtack) return x;
    if (rtid==n_ltack) {
      usz csz = arr_csz(x);
      B s = C1(fne, incG(x));
      Arr* r = TI(x,slice)(x, 0, csz);
      return C2(shape, s, taga(r));
    }
    if (xe > el_f64) goto base;
    if (ia != n) { // csz != 1
      #if SINGELI
      usz csz = arr_csz(x);
      i8 t = -1; bool neg = 0;
      if (xe==el_bit) switch (rtid) {
        CASE_N_OR:                   t=0; break;
        CASE_N_AND:                  t=1; break;
        case n_eq: neg=1; case n_ne: t=2; break;
      }
      if (t != -1) {
        if (neg) x = bit_negate(x);
        u64* rp; B r=m_bitarrc(&rp,x);
        si_scan_bool_stride[t](bitany_ptr(x), rp, ia, csz);
        if (neg) r = bit_negate(r);
        decG(x); return r;
      }
      if (rtid==n_floor | rtid==n_ceil) {
        // boolean was handled as CASE_N_AND
        B r; void* rp = m_tyarrc(&r, elWidth(xe), x, el2t(xe));
        void* xp = tyany_ptr(x);
        si_scan_stride_minmax[4*(rtid==n_ceil) + xe-el_i8](xp, rp, ia, csz);
        decG(x); return r;
      }
      if (rtid==n_add) {
        if (xe==el_bit) { x = taga(cpyI8Arr(x)); xe=el_i8; }
        restart:;
        B r; void* rp = m_tyarrc(&r, elWidth(xe), x, el2t(xe));
        void* xp = tyany_ptr(x);
        bool done = si_scan_stride_add[xe-el_i8](xp, rp, ia, csz);
        if (!done) {
          decG(r);
          switch (++xe) { default: UD;
            case el_i16: x = taga(cpyI16Arr(x)); break;
            case el_i32: x = taga(cpyI32Arr(x)); break;
            case el_f64: x = taga(cpyF64Arr(x)); break;
          }
          goto restart;
        }
        decG(x); return r;
      }
      #endif
      goto base;
    }
    
    if (xe==el_bit) switch (rtid) { default: goto base;
      case n_add: return scan_add_bool(x, ia); // +
      CASE_N_OR:  return scan_or(x, ia);       // ∨⌈
      CASE_N_AND: return scan_and(x, ia);      // ∧×⌊
      case n_ne:  return scan_ne(x, 0, ia);    // ≠
      case n_eq:  return scan_eq(x,    ia);    // =
      case n_lt:  return scan_lt(x, 0, ia);    // <
      case n_le:  return bit_negate(scan_lt(bit_negate(x), 0, ia));            // ≤
      case n_gt:  x=bit_negate(x); *bitarr_ptr(x)^= 1; return scan_and(x, ia); // >
      case n_ge:  x=bit_negate(x); *bitarr_ptr(x)^= 1; return scan_or (x, ia); // ≥
      case n_sub:{B t=m_f64(2 * (*bitarr_ptr(x) & 1)); return C2(sub, t, scan_add_bool(x, ia)); } // -
    }
    if (rtid==n_add) return scan_plus(0, x, xe, ia); // +
    if (rtid==n_floor) return scan_min_num(x, xe, ia); // ⌊
    if (rtid==n_ceil ) return scan_max_num(x, xe, ia); // ⌈
    if (rtid==n_ne) { // ≠
      if (!elInt(xe)) goto base;
      f64 x0 = o2fG(IGetU(x,0));
      if (!q_fbit(x0)) goto base;
      u64* rp; B r = m_bitarrc(&rp, x);
      bool c = x0;
      rp[0] = c;
      if (xe==el_i8 ) { i8*  xp=i8any_ptr (x); for (usz i=1; i<ia; i++) { c = c!=xp[i]; bitp_set(rp,i,c); } decG(x); return r; }
      if (xe==el_i16) { i16* xp=i16any_ptr(x); for (usz i=1; i<ia; i++) { c = c!=xp[i]; bitp_set(rp,i,c); } decG(x); return r; }
      if (xe==el_i32) { i32* xp=i32any_ptr(x); for (usz i=1; i<ia; i++) { c = c!=xp[i]; bitp_set(rp,i,c); } decG(x); return r; }
      UD;
    }
    if (rtid==n_or) { x=squeeze_numTry(x, &xe, SQ_ANY); if (xe==el_bit) return scan_or(x, ia); }
  } else if (fun_is_const(f)) {
    return scan_c1_const(c(Md1D,f)->f, x, ia, xe);
  }
  base:;
  if (ia!=n && ia >= 6 * (u64)n && isPervasiveDy(f)) return scan_arith(f, bi_z, x, SH(x));
  SLOW2("𝕎` 𝕩", f, x);
  B xf = getFillR(x);
  
  HArr_p r = m_harr0c(x);
  SGet(x)
  FC2 fc2 = c2fn(f);
  
  if (ia == n) {
    r.a[0] = Get(x,0);
    for (usz i=1; i<ia; i++) r.a[i] = fc2(f, inc(r.a[i-1]), Get(x,i));
  } else {
    usz csz = arr_csz(x);
    usz i = 0;
    for (; i<csz; i++) r.a[i] = Get(x,i);
    for (; i<ia; i++) r.a[i] = fc2(f, inc(r.a[i-csz]), Get(x,i));
  }
  decG(x);
  return withFill(r.b, xf);
}

B scan_c2(Md1D* d, B w, B x) { B f = d->f;
  if (isAtm(x) || RNK(x)==0) thrM("𝕨𝔽`𝕩: 𝕩 cannot have rank 0");
  ur xr = RNK(x); usz* xsh = SH(x); usz ia = IA(x);
  if (isArr(w)? !ptr_eqShape(SH(w), RNK(w), xsh+1, xr-1) : xr!=1) thrF("𝕨𝔽`𝕩: Shape of 𝕨 must match the cell of 𝕩 (%H ≡ ≢𝕨, %H ≡ ≢𝕩)", w, x);
  if (ia==0) { dec(w); return x; }
  if (RARE(!isFun(f))) return scan_c2_const(errMd(f), x, ia);
  u8 xe = TI(x,elType);
  if (RTID(f) != RTID_NONE) {
    u8 rtid = RTID(f);
    if (rtid==n_rtack) { dec(w); return x; }
    if (rtid==n_ltack) return C2(shape, C1(fne, x), w);
    if (!(elNum(xe) && xe<=el_f64)) goto base;
    if (xr!=1 && *SH(x)!=ia) goto base;
    if (!isF64(w)) goto base;
    
    if (rtid==n_floor) return scan2_min_num(w, x, xe, ia); // ⌊
    if (rtid==n_ceil ) return scan2_max_num(w, x, xe, ia); // ⌈
    
    if (rtid==n_add) { // +
      if (xe==el_bit) {
        i64 wv;
        if (!q_i64o(&wv, w)) goto base;
        if (wv<=(-(1LL<<53)) || wv>=(1LL<<53) || wv+(i64)ia >= (1LL<<53)) goto base;
        B t = scan_add_bool(x, ia);
        return wv==0? t : C2(add, w, t);
      }
      
      if (elInt(xe)) return scan_plus(o2fG(w), x, xe, ia);
    }
    
    if (rtid==n_ne) { // ≠
      bool wBit = q_bit(w);
      if (xe==el_bit) return scan_ne(x, -(u64)(wBit? o2bG(w) : 1&~*bitany_ptr(x)), ia);
      if (!wBit || !elInt(xe)) goto base;
      bool c = o2bG(w);
      u64* rp; B r = m_bitarrc(&rp, x);
      if (xe==el_i8 ) { i8*  xp=i8any_ptr (x); for (usz i=0; i<ia; i++) { c^= xp[i]; bitp_set(rp,i,c); } decG(x); return r; }
      if (xe==el_i16) { i16* xp=i16any_ptr(x); for (usz i=0; i<ia; i++) { c^= xp[i]; bitp_set(rp,i,c); } decG(x); return r; }
      if (xe==el_i32) { i32* xp=i32any_ptr(x); for (usz i=0; i<ia; i++) { c^= xp[i]; bitp_set(rp,i,c); } decG(x); return r; }
      UD;
    }
    
    if (xe==el_bit && q_bit(w)) {
      // ⌊ & ⌈ handled above
      if (rtid==n_or               ) return !o2bG(w)? scan_or(x, ia)  : i64EachDec(1, x); // ∨
      if (rtid==n_and | rtid==n_mul) return  o2bG(w)? scan_and(x, ia) : i64EachDec(0, x); // ∧×
      if (rtid==n_lt)                return scan_lt(x, bitx(w), ia); // <
    }
  } else if (fun_is_const(f)) {
    return scan_c2_const(c(Md1D,f)->f, x, ia);
  }
  base:;
  if (xr>1 && ia >= 6 * (u64)*SH(x) && isPervasiveDy(f)) return scan_arith(f, w, x, SH(x));
  SLOW3("𝕨 F` 𝕩", w, x, f);
  B wf = getFillR(w);
  
  usz i = 0;
  HArr_p r = m_harr0c(x);
  SGet(x)
  FC2 fc2 = c2fn(f);
  
  if (isArr(w)) {
    usz csz = arr_csz(x);
    SGet(w)
    for (; i < csz; i++) r.a[i] = fc2(f, Get(w,i), Get(x,i));
    for (; i < ia; i++) r.a[i] = fc2(f, inc(r.a[i-csz]), Get(x,i));
    decG(w);
  } else {
    B pr = r.a[0] = fc2(f, w, Get(x,0)); i++;
    for (; i < ia; i++) r.a[i] = pr = fc2(f, inc(pr), Get(x,i));
  }
  decG(x);
  return withFill(r.b, wf);
}

// scan cells of size m, stride 1
B scan_rows_bit(u8 rtid, B x, usz m) {
  assert(isArr(x) && TI(x,elType)==el_bit);
  #if SINGELI
  switch (rtid) { default: return bi_N;
    case n_eq: return bit_negate(scan_rows_bit(n_ne, bit_negate(x), m));
    CASE_N_AND: CASE_N_OR: case n_ne: case n_ltack: {
      usz ia = IA(x);
      u64* xp = bitany_ptr(x);
      u64* rp; B r = m_bitarrc(&rp, x);
      switch (rtid) { default:UD;
        CASE_N_AND:   si_scan_rows_and  (xp, rp, ia, m); break;
        CASE_N_OR:    si_scan_rows_or   (xp, rp, ia, m); break;
        case n_ne:    si_scan_rows_ne   (xp, rp, ia, m); break;
        case n_ltack: si_scan_rows_ltack(xp, rp, ia, m); break;
      }
      decG(x); return r;
    }
    case n_add: case n_sub: {
      usz ia = IA(x);
      if (m >= 128) return bi_N;
      usz bl = 128; // block size
      i8 buf[bl]; i8 c = 0;
      u64* xp = bitany_ptr(x);
      i8* rp; B r = m_i8arrc(&rp, x);
      static const u64 ms[7] = { 0x00ff00ff00ff00ff, 0x00ff0000ff0000ff, 0x000000ff000000ff, 0x0000ff00000000ff, 0x00ff0000000000ff, 0xff000000000000ff, 0 };
      u64 mm = ms[IMIN(m-2, 6)]; usz mk = m*(POPC(mm)/8);
      for (usz i = 0, j = m; i < ia; i += bl) {
        usz len = ia - i; if (len > bl) len = bl;
        usz e = i + len;
        si_bcs8(xp + i/64, buf, len);
        memset(rp+i, -c, len);
        i8* bi = buf; bi-=i; // yeah this makes the pointer go out of bounds, but whatever
        assert(j > i);
        if (mk) while (j+mk <= e) { storeu_u64(rp+j, loadu_u64(bi+j-1) & mm); j+=mk; }
        for (; j < e; j += m) rp[j] = bi[j-1];
        si_scan_max_init_i8(rp+i, rp+i, len, I8_MIN);
        for (usz k = i; k < e; k++) rp[k] = bi[k] - rp[k];
        if (j == e) { j += m; c = 0; } else c = rp[e-1];
      }
      if (rtid!=n_sub) { decG(x); return r; }
      return C2(sub, C2(mul, m_f64(2), scan_rows_bit(n_ltack, x, m)), r);
    }
  }
  #else
  return bi_N;
  #endif
}
