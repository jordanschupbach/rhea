/* Eight transforms of 8 points and twiddle factors: long code without branches. */
#define ADD(a, b) { float r_ = re[a] - re[b], i_ = im[a] - im[b]; re[a] += re[b]; im[a] += im[b]; re[b] = r_; im[b] = i_; }
#define TURN(a) { float r_ = re[a]; re[a] = im[a]; im[a] = -r_; }
#define HALF(a, s) { float r_ = re[a]; re[a] = 0.70710678f * (s * re[a] + im[a]); im[a] = 0.70710678f * (s * im[a] - r_); }
#define FFT8(a, b, c, d, e, f, g, h) \
    ADD(a, e) ADD(b, f) ADD(c, g) ADD(d, h) HALF(f, 1.0f) TURN(g) HALF(h, -1.0f) \
    ADD(a, c) ADD(b, d) ADD(e, g) ADD(f, h) TURN(d) TURN(h) ADD(a, b) ADD(c, d) ADD(e, f) ADD(g, h)
#define TWIDDLE(k) { float p_ = -6.2831853f * (float)(k * j) / 64.0f, c_ = COS(p_), s_ = SIN(p_), r_ = re[k]; re[k] = c_ * re[k] - s_ * im[k]; im[k] = c_ * im[k] + s_ * r_; }
KERNEL(fft) {
    int i = GID, j = i % 8, base = i / 64 * 64, k;
    float re[8], im[8], sum = SALT;
    for (k = 0; k < 8; k++) { re[k] = in[(base + k * 8 + j) % n]; im[k] = 0.0f; }
    FFT8(0, 1, 2, 3, 4, 5, 6, 7)
    TWIDDLE(1) TWIDDLE(2) TWIDDLE(3) TWIDDLE(4) TWIDDLE(5) TWIDDLE(6) TWIDDLE(7)
    FFT8(0, 1, 2, 3, 4, 5, 6, 7)
    for (k = 0; k < 8; k++) sum += re[k] * (float)(k + 1) + im[k];
    out[i] = sum;
}
