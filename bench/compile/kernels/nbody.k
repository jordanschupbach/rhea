/* Forces on one body by all others: four floats each. */
KERNEL(nbody) {
    int i = GID, j, m = n / 4, me = i % m;
    float x = in[me * 4], y = in[me * 4 + 1], z = in[me * 4 + 2], fx = 0.0f, fy = 0.0f, fz = 0.0f;
    for (j = 0; j < m; j++) {
        float dx = in[j * 4] - x, dy = in[j * 4 + 1] - y, dz = in[j * 4 + 2] - z;
        float r = dx * dx + dy * dy + dz * dz + 0.01f + SALT, k = 1.0f / SQRT(r), s = in[j * 4 + 3] * k * k * k;
        fx += dx * s; fy += dy * s; fz += dz * s;
    }
    out[i] = fx + 2.0f * fy + 3.0f * fz;
}
