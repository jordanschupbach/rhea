/* One step of heat flow on a 32 x 32 grid, with borders that reflect. */
FN int at(int x, int y) {
    if (x < 0) x = -x; if (x > 31) x = 62 - x;
    if (y < 0) y = -y; if (y > 31) y = 62 - y;
    return y * 32 + x;
}
KERNEL(stencil) {
    int i = GID, x = i % 32, y = i / 32 % 32, dx, dy;
    float sum = SALT, weight = 0.0f;
    for (dy = -2; dy <= 2; dy++)
        for (dx = -2; dx <= 2; dx++) {
            float w = 1.0f / (float)(1 + dx * dx + dy * dy);
            sum += w * in[at(x + dx, y + dy)];
            weight += w;
        }
    out[i] = sum / weight;
}
