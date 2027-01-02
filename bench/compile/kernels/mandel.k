/* A loop that ends at another time for each work-item. */
KERNEL(mandel) {
    int i = GID, k = 0;
    float cx = -2.0f + 3.0f * (float)(i % 32) / 32.0f, cy = -1.5f + 3.0f * (float)(i / 32) / 32.0f, a = in[i] * 0.001f + SALT, b = 0.0f;
    while (k < 200 && a * a + b * b < 4.0f) { float t = a * a - b * b + cx; b = 2.0f * a * b + cy; a = t; k++; }
    out[i] = (float)k;
}
