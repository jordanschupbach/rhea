/* The derivatives of the built-in functions, for dual.c. __rh_dI_NAME_TYPE is the derivative of NAME with respect to argument I: it has
   the arguments of NAME, and its result r. __rh_eI_NAME_TYPE is that of the second result, which NAME stores. */
#define RULES(T, S, I) \
T __rh_psi_##S(T x) { /* digamma */ \
    T s = 0, r; \
    if (x <= 0) { if (floor(x) == x) return s / s; s = -(T)M_PI_ / tanpi(x); x = 1 - x; } \
    while (x < 10) { s -= 1 / x; x += 1; } \
    r = 1 / (x * x); \
    return s + log(x) - (T)0.5 / x - r * ((T)1 / 12 - r * ((T)1 / 120 - r * ((T)1 / 252 - r * ((T)1 / 240 - r * ((T)1 / 132 - r * ((T)691 / 32760 - r / 12)))))); \
} \
T __rh_d0_div_##S(T a, T b, T r) { return 1 / b; } \
T __rh_d1_div_##S(T a, T b, T r) { return -r * (1 / b); } \
T __rh_d0_recip_##S(T a, T r) { return -r * r; } \
T __rh_d0_sqrt_##S(T a, T r) { return (T)0.5 / r; } \
T __rh_d0_rsqrt_##S(T a, T r) { return (T)-0.5 * r / a; } \
T __rh_d0_cbrt_##S(T a, T r) { return 1 / (3 * r * r); } \
T __rh_d0_fabs_##S(T a, T r) { return copysign((T)1, a); } \
T __rh_d0_exp_##S(T a, T r) { return r; } \
T __rh_d0_exp2_##S(T a, T r) { return r * (T)M_LN2_; } \
T __rh_d0_exp10_##S(T a, T r) { return r * (T)M_LN10_; } \
T __rh_d0_expm1_##S(T a, T r) { return r + 1; } \
T __rh_d0_log_##S(T a, T r) { return 1 / a; } \
T __rh_d0_log2_##S(T a, T r) { return 1 / (a * (T)M_LN2_); } \
T __rh_d0_log10_##S(T a, T r) { return 1 / (a * (T)M_LN10_); } \
T __rh_d0_log1p_##S(T a, T r) { return 1 / (1 + a); } \
T __rh_d0_sin_##S(T a, T r) { return cos(a); } \
T __rh_d0_cos_##S(T a, T r) { return -sin(a); } \
T __rh_d0_tan_##S(T a, T r) { return 1 + r * r; } \
T __rh_d0_sinpi_##S(T a, T r) { return (T)M_PI_ * cospi(a); } \
T __rh_d0_cospi_##S(T a, T r) { return -(T)M_PI_ * sinpi(a); } \
T __rh_d0_tanpi_##S(T a, T r) { return (T)M_PI_ * (1 + r * r); } \
T __rh_d0_asin_##S(T a, T r) { return rsqrt((1 - a) * (1 + a)); } \
T __rh_d0_acos_##S(T a, T r) { return -rsqrt((1 - a) * (1 + a)); } \
T __rh_d0_atan_##S(T a, T r) { return 1 / (1 + a * a); } \
T __rh_d0_asinpi_##S(T a, T r) { return rsqrt((1 - a) * (1 + a)) / (T)M_PI_; } \
T __rh_d0_acospi_##S(T a, T r) { return -rsqrt((1 - a) * (1 + a)) / (T)M_PI_; } \
T __rh_d0_atanpi_##S(T a, T r) { return 1 / ((1 + a * a) * (T)M_PI_); } \
T __rh_d0_sinh_##S(T a, T r) { return cosh(a); } \
T __rh_d0_cosh_##S(T a, T r) { return sinh(a); } \
T __rh_d0_tanh_##S(T a, T r) { T c = 1 / cosh(a); return c * c; } \
T __rh_d0_asinh_##S(T a, T r) { return 1 / hypot((T)1, a); } \
T __rh_d0_acosh_##S(T a, T r) { return rsqrt(a - 1) * rsqrt(a + 1); } \
T __rh_d0_atanh_##S(T a, T r) { return 1 / ((1 - a) * (1 + a)); } \
T __rh_d0_erf_##S(T a, T r) { return (T)1.12837916709551257390 * exp(-a * a); } \
T __rh_d0_erfc_##S(T a, T r) { return (T)-1.12837916709551257390 * exp(-a * a); } \
T __rh_d0_lgamma_##S(T a, T r) { return __rh_psi_##S(a); } \
T __rh_d0_lgamma_r_##S(T a, int s, T r) { return __rh_psi_##S(a); } \
T __rh_d0_tgamma_##S(T a, T r) { return r * __rh_psi_##S(a); } \
T __rh_d0_degrees_##S(T a, T r) { return (T)57.2957795130823208768; } \
T __rh_d0_radians_##S(T a, T r) { return (T)0.01745329251994329577; } \
T __rh_d0_atan2_##S(T a, T b, T r) { T h = 1 / hypot(a, b); return b * h * h; } \
T __rh_d1_atan2_##S(T a, T b, T r) { T h = 1 / hypot(a, b); return -a * h * h; } \
T __rh_d0_atan2pi_##S(T a, T b, T r) { T h = 1 / hypot(a, b); return b * h * h / (T)M_PI_; } \
T __rh_d1_atan2pi_##S(T a, T b, T r) { T h = 1 / hypot(a, b); return -a * h * h / (T)M_PI_; } \
T __rh_d0_hypot_##S(T a, T b, T r) { return r == 0 ? 0 : a / r; } \
T __rh_d1_hypot_##S(T a, T b, T r) { return r == 0 ? 0 : b / r; } \
T __rh_d0_pow_##S(T a, T b, T r) { return b == 0 ? 0 : b * pow(a, b - 1); } \
T __rh_d1_pow_##S(T a, T b, T r) { return a == 0 && b >= 0 ? 0 : r * log(a); } \
T __rh_d0_powr_##S(T a, T b, T r) { return b == 0 ? 0 : b * powr(a, b - 1); } \
T __rh_d1_powr_##S(T a, T b, T r) { return a == 0 && b >= 0 ? 0 : r * log(a); } \
T __rh_d0_pown_##S(T a, int n, T r) { return n == 0 ? 0 : n * pown(a, n - 1); } \
T __rh_d0_rootn_##S(T a, int n, T r) { return r / (n * a); } \
T __rh_d0_ldexp_##S(T a, int n, T r) { return ldexp((T)1, n); } \
T __rh_d0_fmod_##S(T a, T b, T r) { return 1; } \
T __rh_d1_fmod_##S(T a, T b, T r) { return -trunc(a / b); } \
T __rh_d0_remainder_##S(T a, T b, T r) { return 1; } \
T __rh_d1_remainder_##S(T a, T b, T r) { return -rint((a - r) / b); } \
T __rh_d0_remquo_##S(T a, T b, int q, T r) { return 1; } \
T __rh_d1_remquo_##S(T a, T b, int q, T r) { return -rint((a - r) / b); } \
T __rh_d0_fmax_##S(T a, T b, T r) { return a >= b || b != b; } \
T __rh_d1_fmax_##S(T a, T b, T r) { return !(a >= b || b != b); } \
T __rh_d0_fmin_##S(T a, T b, T r) { return a <= b || b != b; } \
T __rh_d1_fmin_##S(T a, T b, T r) { return !(a <= b || b != b); } \
T __rh_d0_max_##S(T a, T b, T r) { return !(a < b); } \
T __rh_d1_max_##S(T a, T b, T r) { return a < b; } \
T __rh_d0_min_##S(T a, T b, T r) { return !(b < a); } \
T __rh_d1_min_##S(T a, T b, T r) { return b < a; } \
T __rh_d0_clamp_##S(T a, T b, T c, T r) { return a >= b && a <= c; } \
T __rh_d1_clamp_##S(T a, T b, T c, T r) { return a < b && b <= c; } \
T __rh_d2_clamp_##S(T a, T b, T c, T r) { return max(a, b) > c; } \
T __rh_d0_maxmag_##S(T a, T b, T r) { return fabs(a) > fabs(b) || (fabs(a) == fabs(b) && a >= b); } \
T __rh_d1_maxmag_##S(T a, T b, T r) { return !(fabs(a) > fabs(b) || (fabs(a) == fabs(b) && a >= b)); } \
T __rh_d0_minmag_##S(T a, T b, T r) { return fabs(a) < fabs(b) || (fabs(a) == fabs(b) && a <= b); } \
T __rh_d1_minmag_##S(T a, T b, T r) { return !(fabs(a) < fabs(b) || (fabs(a) == fabs(b) && a <= b)); } \
T __rh_d0_fdim_##S(T a, T b, T r) { return a > b; } \
T __rh_d1_fdim_##S(T a, T b, T r) { return -(T)(a > b); } \
T __rh_d0_copysign_##S(T a, T b, T r) { return copysign((T)1, a) * copysign((T)1, b); } \
T __rh_d1_copysign_##S(T a, T b, T r) { return 0; } \
T __rh_d0_nextafter_##S(T a, T b, T r) { return 1; } \
T __rh_d1_nextafter_##S(T a, T b, T r) { return 0; } \
T __rh_d0_fma_##S(T a, T b, T c, T r) { return b; } \
T __rh_d1_fma_##S(T a, T b, T c, T r) { return a; } \
T __rh_d2_fma_##S(T a, T b, T c, T r) { return 1; } \
T __rh_d0_select_##S(T a, T b, I c, T r) { return c >= 0; } \
T __rh_d1_select_##S(T a, T b, I c, T r) { return c < 0; } \
T __rh_d0_mix_##S(T a, T b, T c, T r) { return 1 - c; } \
T __rh_d1_mix_##S(T a, T b, T c, T r) { return c; } \
T __rh_d2_mix_##S(T a, T b, T c, T r) { return b - a; } \
T __rh_dstep_##S(T a, T b, T x) { T t = (x - a) / (b - a); return t > 0 && t < 1 ? 6 * t * (1 - t) / (b - a) : 0; } \
T __rh_d0_smoothstep_##S(T a, T b, T c, T r) { return __rh_dstep_##S(a, b, c) * ((c - b) / (b - a)); } \
T __rh_d1_smoothstep_##S(T a, T b, T c, T r) { return -__rh_dstep_##S(a, b, c) * ((c - a) / (b - a)); } \
T __rh_d2_smoothstep_##S(T a, T b, T c, T r) { return __rh_dstep_##S(a, b, c); } \
T __rh_d0_sincos_##S(T a, T c, T r) { return c; } \
T __rh_e0_sincos_##S(T a, T c, T r) { return -r; } \
T __rh_d0_fract_##S(T a, T c, T r) { return 1; } \
T __rh_d0_modf_##S(T a, T c, T r) { return 1; } \
T __rh_d0_frexp_##S(T a, int e, T r) { return ldexp((T)1, -e); }
#define M_PI_ 3.14159265358979323846
#define M_LN2_ 0.69314718055994530942
#define M_LN10_ 2.30258509299404568402
RULES(float, f32, int)
#ifndef NO_DOUBLE
RULES(double, f64, long)
#endif
#undef RULES
#undef M_PI_
#undef M_LN2_
#undef M_LN10_
