/* Prefix sums within each work-group, with local memory and barriers. Not for plain C. */
KERNEL(scan) {
    LOCAL(float, t, 64);
    int l = LID, s;
    float v = in[GID] + SALT;
    for (s = 1; s < 64; s *= 2) {
        t[l] = v;
        BARRIER;
        if (l >= s) v += t[l - s];
        BARRIER;
    }
    out[GID] = v;
}
