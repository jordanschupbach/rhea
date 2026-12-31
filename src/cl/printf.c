/* Prints what kernels left in the buffer of printf. */

static void print_one(Text *o, const char *spec, int conv, int half, const char *v, rh_Module *m) {
    char f[64];
    size_t n = strlen(spec);
    int64_t i;
    double d;
    memcpy(&i, v, 8);
    memcpy(&d, v, 8);
    if (n > 50) return;
    memcpy(f, spec, n + 1);
    switch (conv) {
    case 'd': case 'i': if (half == 'h') i = (int16_t)i; else if (half == 'H') i = (int8_t)i; else if (half != 'l') i = (int32_t)i; sprintf(f + n, "ll%c", conv); text_f(o, f, (long long)i); break;
    case 'u': case 'o': case 'x': case 'X': {
        uint64_t u = (uint64_t)i;
        if (half == 'h') u = (uint16_t)u; else if (half == 'H') u = (uint8_t)u; else if (half != 'l') u = (uint32_t)u;
        sprintf(f + n, "ll%c", conv);
        text_f(o, f, (unsigned long long)u);
        break;
    }
    case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': sprintf(f + n, "%c", conv); text_f(o, f, d); break;
    case 'c': sprintf(f + n, "c"); text_f(o, f, (int)i); break;
    case 's': sprintf(f + n, "s"); text_f(o, f, i >= 0 && i < m->nstr ? m->str[i].s : "(null)"); break;
    case 'p': sprintf(f + n, "p"); text_f(o, f, (void *)(uintptr_t)i); break;
    }
}

static void print_record(Text *o, const char *f, const char *v, const char *end, rh_Module *m) {
    while (*f) {
        char spec[64];
        size_t n = 0;
        int vec = 1, half = 0, i;
        if (*f != '%') { size_t k = strcspn(f, "%"); text_f(o, "%.*s", (int)k, f); f += k; continue; }
        if (f[1] == '%') { text_f(o, "%%"); f += 2; continue; }
        spec[n++] = *f++;
        while (*f && strchr("-+ #0123456789.", *f)) { if (n < 60) spec[n++] = *f; f++; }
        spec[n] = 0;
        if (*f == 'v') { vec = (int)strtol(f + 1, (char **)&f, 10); if (vec < 1 || vec > 16) vec = 1; }
        if (*f == 'h') { f++; half = 'h'; if (*f == 'h') { f++; half = 'H'; } else if (*f == 'l') { f++; half = 0; } }
        else if (*f == 'l') { f++; half = 'l'; }
        if (!*f) return;
        for (i = 0; i < vec && v + 8 <= end; i++, v += 8) { if (i) text_f(o, ","); print_one(o, spec, *f, half, v, m); }
        f++;
    }
}

static void print_buffer(Launch *l) {
    uint32_t used, at = 8, rec[2];
    Text o = {0};
    memcpy(&used, l->print, 4);
    if (used > l->printsize) used = (uint32_t)l->printsize;
    while (at + 8 <= used) {
        memcpy(rec, l->print + at, 8);
        if (rec[0] < 2 || rec[0] * 4 > used - at || rec[1] >= (uint32_t)l->mod->nstr) break; /* the last ones did not fit */
        print_record(&o, l->mod->str[rec[1]].s, l->print + at + 8, l->print + at + rec[0] * 4, l->mod);
        at += rec[0] * 4;
    }
    if (o.p) { fwrite(o.p, 1, o.n, stdout); fflush(stdout); }
    free(o.p);
}
