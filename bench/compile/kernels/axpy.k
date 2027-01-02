KERNEL(axpy) { int i = GID; out[i] = 2.5f * in[i] + 1.0f + SALT; }
