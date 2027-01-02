/* Events, command queues, and the commands. Every queue has a thread that
   executes its commands one after the other. */

typedef void (CL_CALLBACK *EventFn)(cl_event, cl_int, void *);

static _Thread_local int in_queue; /* this is the thread of a queue */
static int ending;                  /* queues whose thread is at its end, or soon */

/* Waits for the thread of a queue while cond holds. That thread needs only a moment, unless a
   callback in it waits for us in turn: so not for ever. The lock is held. */
#define A_MOMENT(cond) do { \
        struct timespec until_; \
        clock_gettime(CLOCK_REALTIME, &until_); \
        until_.tv_sec++; \
        while ((cond) && !pthread_cond_timedwait(&Gcond, &G, &until_)) {} \
    } while (0)

/* The thread of the queue frees it, and with it often the last reference to the context, which
   closes the device. So we wait for that, or it could still be at it when the program ends. */
static void queue_drop(cl_command_queue q) {
    int idle;
    if (atomic_fetch_sub(&q->hold, 1) > 1) return;
    pthread_mutex_lock(&G);
    idle = !q->head && !q->running;
    q->stop = 1;
    q->counted = idle;
    ending += idle;
    pthread_cond_broadcast(&Gcond);
    if (idle && !in_queue) A_MOMENT(ending);
    pthread_mutex_unlock(&G);
}

static void launch_free(Launch *l) {
    if (!l) return;
    if (l->kernel) rhea_clReleaseKernel(l->kernel);
    free(l->block); free(l->arg); free(l->print); free(l);
}

static void event_cleanup(cl_event e) { /* what the command needed */
    cl_uint i;
    for (i = 0; i < e->nwait; i++) rhea_clReleaseEvent(e->wait[i]);
    for (i = 0; i < e->nmems; i++) rhea_clReleaseMemObject(e->mems[i]);
    if (e->mem) rhea_clReleaseMemObject(e->mem);
    if (e->mem2) rhea_clReleaseMemObject(e->mem2);
    launch_free(e->launch);
    free(e->wait); free(e->mems);
    if (e->native) free(e->ptr);
    e->wait = NULL; e->mems = NULL; e->mem = e->mem2 = NULL; e->launch = NULL; e->nwait = e->nmems = 0; e->native = NULL;
}

API(cl_int, clRetainEvent, (cl_event e)) { if (!ISOBJ(e, MAGIC_EVENT)) return CL_INVALID_EVENT; atomic_fetch_add(&e->ref, 1); return CL_SUCCESS; }
API(cl_int, clReleaseEvent, (cl_event e)) {
    Callback *b, *n;
    cl_command_queue q;
    cl_context c;
    if (!ISOBJ(e, MAGIC_EVENT)) return CL_INVALID_EVENT;
    if (atomic_fetch_sub(&e->ref, 1) > 1) return CL_SUCCESS;
    e->magic = 0;
    event_cleanup(e);
    for (b = e->cb; b; b = n) { n = b->next; free(b); }
    q = e->queue;
    c = e->ctx;
    free(e);
    if (q) queue_drop(q);
    return rhea_clReleaseContext(c);
}

/* Sets the status, and calls the callbacks for it. */
static void event_status(cl_event e, cl_int s) {
    Callback *run = NULL, **end = &run, **p, *b;
    pthread_mutex_lock(&G);
    e->status = s;
    if (s < 0 && s != CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST && e->queue) e->queue->failed = s;
    if (s >= 0) { cl_ulong t = now(), *v = &e->time[CL_QUEUED - s]; if (!*v) *v = t; }
    else { int i; for (i = 1; i < 4; i++) if (!e->time[i]) e->time[i] = now(); }
    for (p = &e->cb; (b = *p) != NULL;) if (s <= b->type) { *p = b->next; b->next = NULL; *end = b; end = &b->next; } else p = &b->next;
    if (s <= CL_COMPLETE) pthread_cond_broadcast(&Gcond); /* nobody waits for less */
    pthread_mutex_unlock(&G);
    while ((b = run) != NULL) { run = b->next; ((EventFn)b->fn)(e, s < 0 ? s : b->type, b->user); free(b); }
}

static int event_ready(cl_event e, cl_int *failed) {
    cl_uint i;
    for (i = 0; i < e->nwait; i++) {
        if (e->wait[i]->status > CL_COMPLETE) return 0;
        if (e->wait[i]->status < 0) *failed = CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST;
    }
    return 1;
}

static cl_int command_run(cl_event e);
static cl_int prepare_kernel(cl_event e, cl_device_id d);

/* Waiting for something short: looks for a while, without the lock, before the thread sleeps. */
#define SPIN(cond) do { cl_ulong until_ = now() + 30000; while ((cond) && now() < until_) {} } while (0)

/* Can e be sent to the device together with what comes before it in the same queue? */
static int event_joins(cl_command_queue q, cl_event e) {
    cl_uint i;
    if (!e->launch || e->launch->print || !e->launch->native) return 0;
    for (i = 0; i < e->nwait; i++) if (e->wait[i]->status > CL_COMPLETE ? e->wait[i]->queue != q : e->wait[i]->status < 0) return 0;
    return 1;
}

/* Takes e, which p points to, from the queue, perhaps with those after it, and runs it. s: an error
   of what it waited for. The lock is held before and after. */
static void queue_step(cl_command_queue q, cl_event *p, cl_event e, cl_int s) {
    cl_event more[RUNS];
    Launch *l[RUNS];
    int ooo = (q->props & CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE) != 0, timed = (q->props & CL_QUEUE_PROFILING_ENABLE) != 0, n = 1, i;
    if (!(*p = e->next)) q->tail = p;
    q->running = more[0] = e;
    if (!s && !ooo && !timed && q->dev->ops->runs && event_joins(q, e)) /* all that wait already */
        while (n < RUNS && q->head && event_joins(q, q->head)) { more[n] = q->head; if (!(q->head = more[n++]->next)) q->tail = &q->head; }
    if (!s && !timed) for (i = 0; i < n; i++) if (!more[i]->cb) more[i]->status = CL_RUNNING; /* nobody wants to know more */
    pthread_mutex_unlock(&G);
    if (!s) {
        for (i = 0; i < n; i++) { if (more[i]->status != CL_RUNNING) { event_status(more[i], CL_SUBMITTED); event_status(more[i], CL_RUNNING); } l[i] = more[i]->launch; }
        if (n > 1) { for (i = 0; i < n && !s; i++) s = prepare_kernel(more[i], q->dev); if (!s) s = q->dev->ops->runs(q->dev, l, n); }
        else s = command_run(e);
    }
    if (s > 0) s = -9999;
    for (i = 0; i < n; i++) event_cleanup(more[i]);
    pthread_mutex_lock(&G);
    q->late = 1;
    if (s < 0 && s != CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST) q->failed = s;
    if (!timed) for (i = 0; i < n; i++) if (!more[i]->cb) more[i]->status = s; /* the others after that, in their order */
    pthread_cond_broadcast(&Gcond);
    pthread_mutex_unlock(&G);
    for (i = 0; i < n; i++) if (more[i]->status > CL_COMPLETE) event_status(more[i], s);
    for (i = 0; i < n; i++) rhea_clReleaseEvent(more[i]);
    pthread_mutex_lock(&G);
    q->running = NULL;
    q->late = 0;
    pthread_cond_broadcast(&Gcond);
}

/* Short commands of the CPU: a thread that waits for the queue runs them itself, which is much
   faster than to wait for another thread. For a moment the thread of the queue leaves them to it. */
enum { HEADSTART = 1500 }; /* ns */
static int event_quick(cl_command_queue q, cl_event e) {
    if (q->props & CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE || !q->dev->ops->quick || e->cb) return 0;
    switch (e->type) {
    case CL_COMMAND_NDRANGE_KERNEL: return e->launch && !e->launch->print && e->launch->native && q->dev->ops->quick(e->launch);
    case CL_COMMAND_READ_BUFFER: case CL_COMMAND_WRITE_BUFFER: case CL_COMMAND_COPY_BUFFER: case CL_COMMAND_FILL_BUFFER: case CL_COMMAND_MARKER: return 1;
    }
    return 0;
}
static int queue_help(cl_command_queue q) { /* runs the next command if it is a quick one; the lock is held */
    cl_event e = q->head;
    cl_int s = CL_SUCCESS;
    int was = in_queue;
    if (!e || q->running || !event_quick(q, e) || !event_ready(e, &s)) return 0;
    in_queue = 1;
    queue_step(q, &q->head, e, s);
    in_queue = was;
    return 1;
}
/* Waits until e is complete, or, if e is NULL, everything in the queue. The lock is held. */
static void queue_wait(cl_command_queue q, cl_event e) {
    uint64_t until = now() + 30000;
#define DONE (e ? *(cl_int volatile *)&e->status <= CL_COMPLETE : !*(cl_event volatile *)&q->head && !*(cl_event volatile *)&q->running)
    while (!DONE) {
        cl_event first;
        if (queue_help(q)) { until = now() + 30000; continue; }
        if (now() >= until) { pthread_cond_wait(&Gcond, &G); continue; }
        /* somebody else is at it, or has to begin: looks for a while, without the lock, before the thread sleeps */
        first = q->running ? NULL : q->head;
        pthread_mutex_unlock(&G);
        while (!DONE && now() < until) { cl_event h = *(cl_event volatile *)&q->head; if (!*(cl_event volatile *)&q->running && h && h != first) break; }
        pthread_mutex_lock(&G);
    }
#undef DONE
}

static void *queue_main(void *arg) {
    cl_command_queue q = arg;
    cl_context c = q->ctx;
    int counted;
    int ooo = (q->props & CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE) != 0;
    in_queue = 1;
    pthread_mutex_lock(&G);
    for (;;) {
        cl_event e, *p;
        cl_int s = CL_SUCCESS;
        if (q->running) { /* by a thread that waits for the queue */
            pthread_mutex_unlock(&G);
            SPIN(*(cl_event volatile *)&q->running);
            pthread_mutex_lock(&G);
            if (q->running) pthread_cond_wait(&Gcond, &G);
            continue;
        }
        if (q->head && !q->stop && now() - q->since < HEADSTART && event_quick(q, q->head)) {
            uint64_t until = q->since + HEADSTART;
            pthread_mutex_unlock(&G);
            while (now() < until && *(cl_event volatile *)&q->head && !*(cl_event volatile *)&q->running) {}
            pthread_mutex_lock(&G);
            if (q->running || !q->head) continue;
        }
        for (p = &q->head; (e = *p) != NULL; p = &e->next) {
            if ((!e->all || e == q->head) && event_ready(e, &s)) break;
            s = CL_SUCCESS;
            if (!ooo || e->blocks) { e = NULL; break; }
        }
        if (!e) {
            if (q->stop && !q->head) break;
            if (!q->head) { /* the next command often comes at once */
                pthread_mutex_unlock(&G);
                SPIN(!*(cl_event volatile *)&q->head && !*(int volatile *)&q->stop);
                pthread_mutex_lock(&G);
                if (q->head || q->stop) continue;
            }
            pthread_cond_wait(&Gcond, &G);
            continue;
        }
        queue_step(q, p, e, s);
    }
    counted = q->counted;
    pthread_mutex_unlock(&G);
    q->magic = 0;
    free(q->propv);
    free(q);
    rhea_clReleaseContext(c);
    if (counted) {
        pthread_mutex_lock(&G);
        ending--;
        pthread_cond_broadcast(&Gcond);
        pthread_mutex_unlock(&G);
    }
    return NULL;
}

API(cl_command_queue, clCreateCommandQueueWithProperties, (cl_context c, cl_device_id d, const cl_queue_properties *props, cl_int *err)) {
    cl_command_queue q;
    cl_command_queue_properties v = 0;
    pthread_attr_t a;
    size_t n = 0;
    int e;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (!isdev(d) || !ctx_has(c, d)) FAIL(CL_INVALID_DEVICE);
    if (props) {
        for (; props[n]; n += 2) {
            if (props[n] == CL_QUEUE_PROPERTIES) v = (cl_command_queue_properties)props[n + 1];
            else if (props[n] == CL_QUEUE_SIZE) FAIL(CL_INVALID_QUEUE_PROPERTIES);
            else FAIL(CL_INVALID_VALUE);
        }
        n++;
    }
    if (v & ~(cl_command_queue_properties)(CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE | CL_QUEUE_PROFILING_ENABLE | CL_QUEUE_ON_DEVICE | CL_QUEUE_ON_DEVICE_DEFAULT)) FAIL(CL_INVALID_VALUE);
    if (v & (CL_QUEUE_ON_DEVICE | CL_QUEUE_ON_DEVICE_DEFAULT)) FAIL(CL_INVALID_QUEUE_PROPERTIES);
    if (!(q = obj_new(sizeof *q, MAGIC_QUEUE))) FAIL(CL_OUT_OF_HOST_MEMORY);
    q->ctx = c; q->dev = d; q->props = v;
    q->tail = &q->head;
    atomic_init(&q->hold, 1);
    if (n && (q->propv = malloc(n * sizeof *props))) { memcpy(q->propv, props, n * sizeof *props); q->npropv = n; }
    rhea_clRetainContext(c);
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, (size_t)64 << 20);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    e = pthread_create(&q->thread, &a, queue_main, q);
    pthread_attr_destroy(&a);
    if (e) { free(q->propv); free(q); rhea_clReleaseContext(c); FAIL(CL_OUT_OF_RESOURCES); }
    if (err) *err = CL_SUCCESS;
    return q;
}

API(cl_command_queue, clCreateCommandQueue, (cl_context c, cl_device_id d, cl_command_queue_properties v, cl_int *err)) {
    cl_queue_properties p[3];
    cl_command_queue q;
    p[0] = CL_QUEUE_PROPERTIES; p[1] = v; p[2] = 0;
    if ((q = rhea_clCreateCommandQueueWithProperties(c, d, p, err)) != NULL) q->npropv = 0;
    return q;
}

API(cl_int, clRetainCommandQueue, (cl_command_queue q)) { if (!ISOBJ(q, MAGIC_QUEUE)) return CL_INVALID_COMMAND_QUEUE; atomic_fetch_add(&q->ref, 1); return CL_SUCCESS; }
API(cl_int, clReleaseCommandQueue, (cl_command_queue q)) {
    if (!ISOBJ(q, MAGIC_QUEUE)) return CL_INVALID_COMMAND_QUEUE;
    if (atomic_fetch_sub(&q->ref, 1) > 1) return CL_SUCCESS;
    if (!in_queue) { /* its last command may be complete, but not yet put away */
        pthread_mutex_lock(&G);
        A_MOMENT(!q->head && q->running && q->late);
        pthread_mutex_unlock(&G);
    }
    queue_drop(q);
    return CL_SUCCESS;
}

API(cl_int, clGetCommandQueueInfo, (cl_command_queue q, cl_command_queue_info what, size_t cap, void *out, size_t *ret)) {
    if (!ISOBJ(q, MAGIC_QUEUE)) return CL_INVALID_COMMAND_QUEUE;
    switch (what) {
    case CL_QUEUE_CONTEXT: INFO(cl_context, q->ctx);
    case CL_QUEUE_DEVICE: INFO(cl_device_id, q->dev);
    case CL_QUEUE_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&q->ref));
    case CL_QUEUE_PROPERTIES: INFO(cl_command_queue_properties, q->props);
    case CL_QUEUE_PROPERTIES_ARRAY: return info(q->propv, q->npropv * sizeof *q->propv, cap, out, ret);
    case CL_QUEUE_DEVICE_DEFAULT: INFO(cl_command_queue, NULL);
    case CL_QUEUE_SIZE: return CL_INVALID_COMMAND_QUEUE;
    }
    return CL_INVALID_VALUE;
}
API(cl_int, clSetCommandQueueProperty, (cl_command_queue q, cl_command_queue_properties v, cl_bool on, cl_command_queue_properties *old)) { (void)v; (void)on; (void)old; return ISOBJ(q, MAGIC_QUEUE) ? CL_INVALID_OPERATION : CL_INVALID_COMMAND_QUEUE; }
API(cl_int, clSetDefaultDeviceCommandQueue, (cl_context c, cl_device_id d, cl_command_queue q)) { (void)d; (void)q; return ISOBJ(c, MAGIC_CTX) ? CL_INVALID_OPERATION : CL_INVALID_CONTEXT; }

/* ---- events ---- */

API(cl_event, clCreateUserEvent, (cl_context c, cl_int *err)) {
    cl_event e;
    if (!ISOBJ(c, MAGIC_CTX)) FAIL(CL_INVALID_CONTEXT);
    if (!(e = obj_new(sizeof *e, MAGIC_EVENT))) FAIL(CL_OUT_OF_HOST_MEMORY);
    e->ctx = c;
    rhea_clRetainContext(c);
    e->type = CL_COMMAND_USER;
    e->status = CL_SUBMITTED;
    if (err) *err = CL_SUCCESS;
    return e;
}

API(cl_int, clSetUserEventStatus, (cl_event e, cl_int s)) {
    int done;
    if (!ISOBJ(e, MAGIC_EVENT) || e->type != CL_COMMAND_USER) return CL_INVALID_EVENT;
    if (s > 0) return CL_INVALID_VALUE;
    pthread_mutex_lock(&G);
    done = e->status <= 0;
    pthread_mutex_unlock(&G);
    if (done) return CL_INVALID_OPERATION;
    event_status(e, s);
    return CL_SUCCESS;
}

API(cl_int, clWaitForEvents, (cl_uint n, const cl_event *v)) {
    cl_uint i;
    cl_int r = CL_SUCCESS;
    if (!n || !v) return CL_INVALID_VALUE;
    for (i = 0; i < n; i++) if (!ISOBJ(v[i], MAGIC_EVENT)) return CL_INVALID_EVENT;
    for (i = 1; i < n; i++) if (v[i]->ctx != v[0]->ctx) return CL_INVALID_CONTEXT;
    pthread_mutex_lock(&G);
    for (i = 0; i < n; i++) {
        if (v[i]->queue) queue_wait(v[i]->queue, v[i]); else while (v[i]->status > CL_COMPLETE) pthread_cond_wait(&Gcond, &G);
        if (v[i]->status < 0) r = CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST;
    }
    pthread_mutex_unlock(&G);
    return r;
}

API(cl_int, clGetEventInfo, (cl_event e, cl_event_info what, size_t cap, void *out, size_t *ret)) {
    cl_int s;
    if (!ISOBJ(e, MAGIC_EVENT)) return CL_INVALID_EVENT;
    switch (what) {
    case CL_EVENT_COMMAND_QUEUE: INFO(cl_command_queue, e->queue);
    case CL_EVENT_CONTEXT: INFO(cl_context, e->ctx);
    case CL_EVENT_COMMAND_TYPE: INFO(cl_command_type, e->type);
    case CL_EVENT_COMMAND_EXECUTION_STATUS: pthread_mutex_lock(&G); s = e->status; pthread_mutex_unlock(&G); INFO(cl_int, s);
    case CL_EVENT_REFERENCE_COUNT: INFO(cl_uint, (cl_uint)atomic_load(&e->ref));
    }
    return CL_INVALID_VALUE;
}

API(cl_int, clSetEventCallback, (cl_event e, cl_int type, EventFn fn, void *user)) {
    Callback *b;
    cl_int s;
    if (!ISOBJ(e, MAGIC_EVENT)) return CL_INVALID_EVENT;
    if (!fn || type < CL_COMPLETE || type > CL_SUBMITTED) return CL_INVALID_VALUE;
    if (!(b = malloc(sizeof *b))) return CL_OUT_OF_HOST_MEMORY;
    b->fn = (void (*)(void))fn; b->user = user; b->type = type;
    pthread_mutex_lock(&G);
    s = e->status;
    if (s > type) { b->next = e->cb; e->cb = b; b = NULL; }
    pthread_mutex_unlock(&G);
    if (b) { free(b); fn(e, s < 0 ? s : type, user); }
    return CL_SUCCESS;
}

API(cl_int, clGetEventProfilingInfo, (cl_event e, cl_profiling_info what, size_t cap, void *out, size_t *ret)) {
    cl_ulong t[4];
    cl_int s;
    if (!ISOBJ(e, MAGIC_EVENT)) return CL_INVALID_EVENT;
    if (!e->queue || !(e->queue->props & CL_QUEUE_PROFILING_ENABLE)) return CL_PROFILING_INFO_NOT_AVAILABLE;
    pthread_mutex_lock(&G);
    s = e->status;
    memcpy(t, e->time, sizeof t);
    pthread_mutex_unlock(&G);
    if (s != CL_COMPLETE) return CL_PROFILING_INFO_NOT_AVAILABLE;
    switch (what) {
    case CL_PROFILING_COMMAND_QUEUED: INFO(cl_ulong, t[0]);
    case CL_PROFILING_COMMAND_SUBMIT: INFO(cl_ulong, t[1]);
    case CL_PROFILING_COMMAND_START: INFO(cl_ulong, t[2]);
    case CL_PROFILING_COMMAND_END: case CL_PROFILING_COMMAND_COMPLETE: INFO(cl_ulong, t[3]);
    }
    return CL_INVALID_VALUE;
}

/* ---- commands ---- */

static cl_int cmd_check(cl_command_queue q, cl_uint n, const cl_event *wait) {
    cl_uint i;
    if (!ISOBJ(q, MAGIC_QUEUE)) return CL_INVALID_COMMAND_QUEUE;
    if ((n != 0) != (wait != NULL)) return CL_INVALID_EVENT_WAIT_LIST;
    for (i = 0; i < n; i++) if (!ISOBJ(wait[i], MAGIC_EVENT)) return CL_INVALID_EVENT_WAIT_LIST;
    for (i = 0; i < n; i++) if (wait[i]->ctx != q->ctx) return CL_INVALID_CONTEXT;
    return CL_SUCCESS;
}

static cl_int mem_check(cl_command_queue q, cl_mem m, size_t off, size_t n) {
    if (!ISOBJ(m, MAGIC_MEM)) return CL_INVALID_MEM_OBJECT;
    if (m->ctx != q->ctx) return CL_INVALID_CONTEXT;
    if (off > m->size || n > m->size - off) return CL_INVALID_VALUE;
    return CL_SUCCESS;
}

static cl_int buf_check(cl_command_queue q, cl_mem m, size_t off, size_t n) { return ISOBJ(m, MAGIC_MEM) && m->img ? CL_INVALID_MEM_OBJECT : mem_check(q, m, off, n); }

static cl_event cmd_new(cl_command_queue q, cl_command_type type, cl_uint n, const cl_event *wait, cl_mem m) {
    cl_event e = obj_new(sizeof *e, MAGIC_EVENT);
    cl_uint i;
    if (!e) return NULL;
    if (n && !(e->wait = malloc(n * sizeof *wait))) { free(e); return NULL; }
    for (i = 0; i < n; i++) { e->wait[i] = wait[i]; rhea_clRetainEvent(wait[i]); }
    e->nwait = n;
    e->ctx = q->ctx;
    rhea_clRetainContext(q->ctx);
    e->queue = q;
    atomic_fetch_add(&q->hold, 1);
    e->type = type;
    e->status = CL_QUEUED;
    if (m) { e->mem = m; rhea_clRetainMemObject(m); }
    return e;
}

static cl_int cmd_submit(cl_event e, cl_bool blocking, cl_event *out) { /* e belongs to the queue from here on */
    cl_command_queue q = e->queue;
    cl_int s;
    if (blocking) rhea_clRetainEvent(e);
    if (out) { rhea_clRetainEvent(e); *out = e; }
    e->time[0] = now();
    pthread_mutex_lock(&G);
    if (!q->head && !q->running) q->since = e->time[0];
    *q->tail = e;
    q->tail = &e->next;
    pthread_cond_broadcast(&Gcond);
    if (!blocking) { pthread_mutex_unlock(&G); return CL_SUCCESS; }
    queue_wait(q, e);
    s = e->status;
    pthread_mutex_unlock(&G);
    rhea_clReleaseEvent(e);
    return s;
}

#define CHECK(x) do { cl_int c_ = (x); if (c_) return c_; } while (0)
#define NEWCMD(e, type, m) cl_event e = cmd_new(q, type, n, wait, m); if (!e) return CL_OUT_OF_HOST_MEMORY

API(cl_int, clFlush, (cl_command_queue q)) { return ISOBJ(q, MAGIC_QUEUE) ? CL_SUCCESS : CL_INVALID_COMMAND_QUEUE; }
API(cl_int, clFinish, (cl_command_queue q)) {
    cl_int e;
    if (!ISOBJ(q, MAGIC_QUEUE)) return CL_INVALID_COMMAND_QUEUE;
    pthread_mutex_lock(&G);
    queue_wait(q, NULL);
    e = q->failed; /* or else nobody would know */
    q->failed = 0;
    pthread_mutex_unlock(&G);
    return e;
}

static cl_int enq_rw(cl_command_queue q, cl_mem m, cl_bool block, size_t off, size_t size, void *p, cl_uint n, const cl_event *wait, cl_event *out, int write) {
    cl_mem_flags no = CL_MEM_HOST_NO_ACCESS | (write ? CL_MEM_HOST_READ_ONLY : CL_MEM_HOST_WRITE_ONLY);
    CHECK(cmd_check(q, n, wait));
    CHECK(buf_check(q, m, off, size));
    if (!p) return CL_INVALID_VALUE;
    if (m->flags & no) return CL_INVALID_OPERATION;
    {
        NEWCMD(e, write ? CL_COMMAND_WRITE_BUFFER : CL_COMMAND_READ_BUFFER, m);
        e->off = off; e->size = size; e->ptr = p;
        return cmd_submit(e, block, out);
    }
}
API(cl_int, clEnqueueReadBuffer, (cl_command_queue q, cl_mem m, cl_bool block, size_t off, size_t size, void *p, cl_uint n, const cl_event *wait, cl_event *out)) { return enq_rw(q, m, block, off, size, p, n, wait, out, 0); }
API(cl_int, clEnqueueWriteBuffer, (cl_command_queue q, cl_mem m, cl_bool block, size_t off, size_t size, const void *p, cl_uint n, const cl_event *wait, cl_event *out)) { return enq_rw(q, m, block, off, size, (void *)(uintptr_t)p, n, wait, out, 1); }

/* fills in the pitches; returns an error if the region does not fit in size bytes */
static cl_int rect_set(Rect *r, const size_t *org, const size_t *reg, size_t row, size_t slice, size_t size) {
    size_t end;
    if (!org || !reg || !reg[0] || !reg[1] || !reg[2]) return CL_INVALID_VALUE;
    if (!row) row = reg[0];
    if (!slice) slice = row * reg[1];
    if (row < reg[0] || slice < row * reg[1] || slice % row) return CL_INVALID_VALUE;
    memcpy(r->org, org, sizeof r->org);
    r->row = row; r->slice = slice;
    r->off = org[2] * slice + org[1] * row + org[0];
    end = r->off + (reg[2] - 1) * slice + (reg[1] - 1) * row + reg[0];
    return end > size ? CL_INVALID_VALUE : CL_SUCCESS;
}

static cl_int enq_rect(cl_command_queue q, cl_mem m, cl_bool block, const size_t *bo, const size_t *ho, const size_t *reg, size_t br, size_t bs, size_t hr, size_t hs, void *p, cl_uint n, const cl_event *wait, cl_event *out, int write) {
    cl_mem_flags no = CL_MEM_HOST_NO_ACCESS | (write ? CL_MEM_HOST_READ_ONLY : CL_MEM_HOST_WRITE_ONLY);
    Rect a, b;
    CHECK(cmd_check(q, n, wait));
    CHECK(buf_check(q, m, 0, 0));
    if (!p) return CL_INVALID_VALUE;
    CHECK(rect_set(&a, bo, reg, br, bs, m->size));
    CHECK(rect_set(&b, ho, reg, hr, hs, (size_t)-1));
    if (m->flags & no) return CL_INVALID_OPERATION;
    {
        NEWCMD(e, write ? CL_COMMAND_WRITE_BUFFER_RECT : CL_COMMAND_READ_BUFFER_RECT, m);
        e->r1 = a; e->r2 = b; e->ptr = p;
        memcpy(e->region, reg, sizeof e->region);
        return cmd_submit(e, block, out);
    }
}
API(cl_int, clEnqueueReadBufferRect, (cl_command_queue q, cl_mem m, cl_bool block, const size_t *bo, const size_t *ho, const size_t *reg, size_t br, size_t bs, size_t hr, size_t hs, void *p, cl_uint n, const cl_event *wait, cl_event *out)) { return enq_rect(q, m, block, bo, ho, reg, br, bs, hr, hs, p, n, wait, out, 0); }
API(cl_int, clEnqueueWriteBufferRect, (cl_command_queue q, cl_mem m, cl_bool block, const size_t *bo, const size_t *ho, const size_t *reg, size_t br, size_t bs, size_t hr, size_t hs, const void *p, cl_uint n, const cl_event *wait, cl_event *out)) { return enq_rect(q, m, block, bo, ho, reg, br, bs, hr, hs, (void *)(uintptr_t)p, n, wait, out, 1); }

API(cl_int, clEnqueueCopyBuffer, (cl_command_queue q, cl_mem s, cl_mem d, size_t so, size_t to, size_t size, cl_uint n, const cl_event *wait, cl_event *out)) {
    CHECK(cmd_check(q, n, wait));
    CHECK(buf_check(q, s, so, size));
    CHECK(buf_check(q, d, to, size));
    if (mem_root(s) == mem_root(d) && s->origin + so < d->origin + to + size && d->origin + to < s->origin + so + size) return CL_MEM_COPY_OVERLAP;
    {
        NEWCMD(e, CL_COMMAND_COPY_BUFFER, s);
        e->mem2 = d; rhea_clRetainMemObject(d);
        e->off = so; e->off2 = to; e->size = size;
        return cmd_submit(e, CL_FALSE, out);
    }
}

API(cl_int, clEnqueueCopyBufferRect, (cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *to, const size_t *reg, size_t sr, size_t ss, size_t dr, size_t ds, cl_uint n, const cl_event *wait, cl_event *out)) {
    Rect a, b;
    CHECK(cmd_check(q, n, wait));
    CHECK(buf_check(q, s, 0, 0));
    CHECK(buf_check(q, d, 0, 0));
    CHECK(rect_set(&a, so, reg, sr, ss, s->size));
    CHECK(rect_set(&b, to, reg, dr, ds, d->size));
    if (mem_root(s) == mem_root(d)) { /* do two rows overlap? */
        size_t y, z, y2, z2;
        size_t len = (reg[2] - 1) * a.slice + (reg[1] - 1) * a.row + reg[0], len2 = (reg[2] - 1) * b.slice + (reg[1] - 1) * b.row + reg[0];
        size_t p = s->origin + a.off, r = d->origin + b.off;
        if (a.row != b.row || a.slice != b.slice) { if (p < r + len2 && r < p + len) return CL_MEM_COPY_OVERLAP; }
        else if (p < r + len2 && r < p + len) for (z = 0; z < reg[2]; z++) for (y = 0; y < reg[1]; y++) for (z2 = 0; z2 < reg[2]; z2++) for (y2 = 0; y2 < reg[1]; y2++) {
            size_t u = p + z * a.slice + y * a.row, v = r + z2 * b.slice + y2 * b.row;
            if (u < v + reg[0] && v < u + reg[0]) return CL_MEM_COPY_OVERLAP;
        }
    }
    {
        NEWCMD(e, CL_COMMAND_COPY_BUFFER_RECT, s);
        e->mem2 = d; rhea_clRetainMemObject(d);
        e->r1 = a; e->r2 = b;
        memcpy(e->region, reg, sizeof e->region);
        return cmd_submit(e, CL_FALSE, out);
    }
}

API(cl_int, clEnqueueFillBuffer, (cl_command_queue q, cl_mem m, const void *pat, size_t ps, size_t off, size_t size, cl_uint n, const cl_event *wait, cl_event *out)) {
    CHECK(cmd_check(q, n, wait));
    CHECK(buf_check(q, m, off, size));
    if (!pat || !ps || ps > 128 || ps & (ps - 1) || off % ps || size % ps) return CL_INVALID_VALUE;
    {
        NEWCMD(e, CL_COMMAND_FILL_BUFFER, m);
        memcpy(e->pattern, pat, ps);
        e->patsize = ps; e->off = off; e->size = size;
        return cmd_submit(e, CL_FALSE, out);
    }
}

static void *enq_map(cl_command_queue q, cl_mem m, cl_command_type type, cl_bool block, cl_map_flags flags, size_t off, size_t size, cl_uint n, const cl_event *wait, cl_event *out, cl_int *err) {
    cl_int s;
    cl_event e;
    cl_mem r;
    struct Mapping *p;
    void *ptr;
    if (!size || !flags || flags & ~(cl_map_flags)(CL_MAP_READ | CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION) || (flags & CL_MAP_WRITE_INVALIDATE_REGION && flags & (CL_MAP_READ | CL_MAP_WRITE))) FAIL(CL_INVALID_VALUE);
    if ((flags & CL_MAP_READ && m->flags & (CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_NO_ACCESS)) || (flags & (CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION) && m->flags & (CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS))) FAIL(CL_INVALID_OPERATION);
    r = mem_root(m);
    pthread_mutex_lock(&r->lock);
    s = mem_hostalloc(r);
    pthread_mutex_unlock(&r->lock);
    if (s) FAIL(CL_MAP_FAILURE);
    if (!(p = malloc(sizeof *p)) || !(e = cmd_new(q, type, n, wait, m))) { free(p); FAIL(CL_OUT_OF_HOST_MEMORY); }
    p->ptr = r->host + m->origin + off;
    p->flags = flags;
    if (m->img) { off = 0; size = m->size; }
    p->off = e->off = off; p->size = e->size = size;
    ptr = p->ptr;
    pthread_mutex_lock(&G);
    p->next = m->mapping;
    m->mapping = p;
    pthread_mutex_unlock(&G);
    atomic_fetch_add(&m->maps, 1);
    e->mapflags = flags;
    s = cmd_submit(e, block, out);
    if (err) *err = s;
    return s ? NULL : ptr;
}
API(void *, clEnqueueMapBuffer, (cl_command_queue q, cl_mem m, cl_bool block, cl_map_flags flags, size_t off, size_t size, cl_uint n, const cl_event *wait, cl_event *out, cl_int *err)) {
    cl_int s = cmd_check(q, n, wait);
    if (s || (s = buf_check(q, m, off, size)) != 0) FAIL(s);
    return enq_map(q, m, CL_COMMAND_MAP_BUFFER, block, flags, off, size, n, wait, out, err);
}

API(cl_int, clEnqueueUnmapMemObject, (cl_command_queue q, cl_mem m, void *ptr, cl_uint n, const cl_event *wait, cl_event *out)) {
    struct Mapping **p, *x;
    cl_map_flags flags;
    size_t off, size;
    CHECK(cmd_check(q, n, wait));
    CHECK(mem_check(q, m, 0, 0));
    pthread_mutex_lock(&G);
    for (p = &m->mapping; *p && (*p)->ptr != ptr; p = &(*p)->next) {}
    if ((x = *p) != NULL) *p = x->next;
    pthread_mutex_unlock(&G);
    if (!x) return CL_INVALID_VALUE;
    flags = x->flags; off = x->off; size = x->size;
    free(x);
    atomic_fetch_sub(&m->maps, 1);
    {
        NEWCMD(e, CL_COMMAND_UNMAP_MEM_OBJECT, m);
        e->mapflags = flags; e->off = off; e->size = size;
        return cmd_submit(e, CL_FALSE, out);
    }
}

API(cl_int, clEnqueueMigrateMemObjects, (cl_command_queue q, cl_uint nm, const cl_mem *mems, cl_mem_migration_flags flags, cl_uint n, const cl_event *wait, cl_event *out)) {
    cl_uint i;
    CHECK(cmd_check(q, n, wait));
    if (!nm || !mems || flags & ~(cl_mem_migration_flags)(CL_MIGRATE_MEM_OBJECT_HOST | CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED)) return CL_INVALID_VALUE;
    for (i = 0; i < nm; i++) CHECK(mem_check(q, mems[i], 0, 0));
    {
        NEWCMD(e, CL_COMMAND_MIGRATE_MEM_OBJECTS, NULL);
        if (!(e->mems = malloc(nm * sizeof *mems))) { rhea_clReleaseEvent(e); return CL_OUT_OF_HOST_MEMORY; }
        for (i = 0; i < nm; i++) { e->mems[i] = mems[i]; rhea_clRetainMemObject(mems[i]); }
        e->nmems = nm;
        e->size = (size_t)flags;
        return cmd_submit(e, CL_FALSE, out);
    }
}

static cl_int enq_marker(cl_command_queue q, cl_command_type type, cl_uint n, const cl_event *wait, cl_event *out) {
    CHECK(cmd_check(q, n, wait));
    {
        NEWCMD(e, type, NULL);
        e->all = !n;
        e->blocks = type == CL_COMMAND_BARRIER;
        return cmd_submit(e, CL_FALSE, out);
    }
}
API(cl_int, clEnqueueMarkerWithWaitList, (cl_command_queue q, cl_uint n, const cl_event *wait, cl_event *out)) { return enq_marker(q, CL_COMMAND_MARKER, n, wait, out); }
API(cl_int, clEnqueueBarrierWithWaitList, (cl_command_queue q, cl_uint n, const cl_event *wait, cl_event *out)) { return enq_marker(q, CL_COMMAND_BARRIER, n, wait, out); }
API(cl_int, clEnqueueMarker, (cl_command_queue q, cl_event *out)) { if (ISOBJ(q, MAGIC_QUEUE) && !out) return CL_INVALID_VALUE; return enq_marker(q, CL_COMMAND_MARKER, 0, NULL, out); }
API(cl_int, clEnqueueBarrier, (cl_command_queue q)) { return enq_marker(q, CL_COMMAND_BARRIER, 0, NULL, NULL); }
API(cl_int, clEnqueueWaitForEvents, (cl_command_queue q, cl_uint n, const cl_event *wait)) { if (ISOBJ(q, MAGIC_QUEUE) && (!n || !wait)) return CL_INVALID_VALUE; return enq_marker(q, CL_COMMAND_BARRIER, n, wait, NULL); }

API(cl_int, clEnqueueNativeKernel, (cl_command_queue q, void (CL_CALLBACK *fn)(void *), void *args, size_t size, cl_uint nm, const cl_mem *mems, const void **locs, cl_uint n, const cl_event *wait, cl_event *out)) {
    cl_uint i;
    char *copy;
    CHECK(cmd_check(q, n, wait));
    if (!fn || (args != NULL) != (size != 0) || (!args && nm) || (nm != 0) != (mems != NULL) || (nm != 0) != (locs != NULL)) return CL_INVALID_VALUE;
    if (!q->dev->host) return CL_INVALID_OPERATION;
    for (i = 0; i < nm; i++) CHECK(mem_check(q, mems[i], 0, 0));
    if (!(copy = malloc(size + 1))) return CL_OUT_OF_HOST_MEMORY;
    if (size) memcpy(copy, args, size);
    {
        cl_event e = cmd_new(q, CL_COMMAND_NATIVE_KERNEL, n, wait, NULL);
        if (e) { e->ptr = copy; e->native = fn; }
        if (!e || (nm && !(e->mems = malloc(nm * sizeof *mems)))) { if (e) rhea_clReleaseEvent(e); else free(copy); return CL_OUT_OF_HOST_MEMORY; }
        for (i = 0; i < nm; i++) {
            uint64_t addr;
            void *p;
            e->mems[i] = mems[i]; rhea_clRetainMemObject(mems[i]); e->nmems++;
            if (mem_on(mems[i], q->dev, 1, &addr)) { rhea_clReleaseEvent(e); return CL_MEM_OBJECT_ALLOCATION_FAILURE; }
            p = (void *)(uintptr_t)addr;
            memcpy(copy + ((const char *)locs[i] - (const char *)args), &p, sizeof p);
        }
        return cmd_submit(e, CL_FALSE, out);
    }
}

/* A good work-group size, when the program leaves the choice to us. */
static void pick_local(cl_device_id d, const rh_Kernel *k, cl_uint dim, const size_t *g, size_t max, size_t *l) {
    size_t left, total = g[0] * g[1] * g[2];
    cl_uint i;
    if (d->host) {
        left = total / (d->units * 8); /* so that every thread gets several */
        if (left > (k->barrier ? 64 : 4096)) left = k->barrier ? 64 : 4096;
    } else left = 256;
    if (left > max) left = max;
    l[0] = l[1] = l[2] = 1;
    for (i = 0; i < dim && left > 1; i++) {
        size_t want = left, x;
        if (!d->host && dim > 1 && i == 0 && want > 32) want = 32;
        if (want > d->maxitem[i]) want = d->maxitem[i];
        for (x = want < g[i] ? want : g[i]; x > 1; x--) if (g[i] % x == 0) break;
        l[i] = x ? x : 1;
        left /= l[i];
    }
}

static cl_int nd_sizes(cl_kernel k, cl_device_id d, int x, cl_uint dim, const size_t *global, const size_t *local, size_t *g, size_t *l, int *empty) {
    size_t max = kern_maxgroup(k, d, x), n = 1;
    cl_uint i;
    const int *reqd = k->k->reqd;
    *empty = !global;
    for (i = 0; i < 3; i++) { g[i] = global && i < dim ? global[i] : 1; if (!g[i]) *empty = 1; }
    if (*empty) return CL_SUCCESS;
    if (local) {
        for (i = 0; i < 3; i++) {
            l[i] = i < dim ? local[i] : 1;
            if (!l[i]) return CL_INVALID_WORK_GROUP_SIZE;
            if (reqd[0] && l[i] != (size_t)reqd[i]) return CL_INVALID_WORK_GROUP_SIZE;
            if (l[i] > d->maxitem[i]) return CL_INVALID_WORK_ITEM_SIZE;
            if (g[i] % l[i]) return CL_INVALID_WORK_GROUP_SIZE;
            n *= l[i];
        }
        if (n > max) return CL_INVALID_WORK_GROUP_SIZE;
    } else if (reqd[0]) {
        for (i = 0; i < 3; i++) { l[i] = (size_t)reqd[i]; if (g[i] % l[i]) return CL_INVALID_WORK_GROUP_SIZE; }
    } else pick_local(d, k->k, dim, g, max, l);
    return CL_SUCCESS;
}

API(cl_int, clEnqueueNDRangeKernel, (cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *off, const size_t *global, const size_t *local, cl_uint n, const cl_event *wait, cl_event *out)) {
    size_t g[3], l[3] = {1, 1, 1};
    int i, x, empty;
    cl_int s;
    Launch *L;
    cl_event e;
    CHECK(cmd_check(q, n, wait));
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if (k->prog->ctx != q->ctx) return CL_INVALID_CONTEXT;
    if ((x = prog_dev(k->prog, q->dev)) < 0 || k->index[x] < 0) return CL_INVALID_PROGRAM_EXECUTABLE;
    for (i = 0; i < k->k->nparam; i++) if (!k->arg[i].set) return CL_INVALID_KERNEL_ARGS;
    if (dim < 1 || dim > 3) return CL_INVALID_WORK_DIMENSION;
    CHECK(nd_sizes(k, q->dev, x, dim, global, local, g, l, &empty));
    if (empty) { s = enq_marker(q, CL_COMMAND_NDRANGE_KERNEL, n, wait, out); return s; }
    for (i = 0; i < (int)dim; i++) if (off && off[i] + g[i] < off[i]) return CL_INVALID_GLOBAL_OFFSET;
    if (kern_local(k, NULL) > q->dev->localsize) return CL_OUT_OF_RESOURCES;
    if (k->nsvm && !q->dev->svm) return CL_INVALID_OPERATION;
    for (i = 0; i < k->k->nparam; i++) if (k->arg[i].mem && !ISOBJ(k->arg[i].mem, MAGIC_MEM)) return CL_INVALID_KERNEL_ARGS;
    if (!(L = calloc(1, sizeof *L))) return CL_OUT_OF_HOST_MEMORY;
    if (!(e = cmd_new(q, CL_COMMAND_NDRANGE_KERNEL, n, wait, NULL))) { free(L); return CL_OUT_OF_HOST_MEMORY; }
    e->launch = L;
    L->build = &k->prog->build[x];
    L->mod = k->prog->build[x].mod;
    L->native = k->prog->build[x].native;
    L->index = k->index[x];
    L->k = &L->mod->kernel[L->index];
    L->blocksize = (size_t)k->k->argsize + sizeof(rh_Hidden);
    L->block = calloc(1, L->blocksize);
    L->arg = calloc((size_t)k->k->nparam + 1, sizeof *L->arg);
    e->mems = calloc((size_t)k->k->nparam + 1 + k->nsvm, sizeof *e->mems);
    if (L->k->uses_printf) { L->printsize = (size_t)1 << 20; L->print = calloc(1, L->printsize); }
    if (!L->block || !L->arg || !e->mems || (L->k->uses_printf && !L->print)) { rhea_clReleaseEvent(e); return CL_OUT_OF_HOST_MEMORY; }
    L->kernel = k;
    rhea_clRetainKernel(k);
    pthread_mutex_lock(&k->lock);
    memcpy(L->block, k->block, (size_t)k->k->argsize);
    memcpy(L->arg, k->arg, (size_t)k->k->nparam * sizeof *L->arg);
    for (i = 0; i < (int)k->nsvm; i++) { rhea_clRetainMemObject(k->svm[i]); e->mems[e->nmems++] = k->svm[i]; }
    L->nsvm = e->nmems;
    pthread_mutex_unlock(&k->lock);
    for (i = 0; i < k->k->nparam; i++) if (L->arg[i].mem) { rhea_clRetainMemObject(L->arg[i].mem); e->mems[e->nmems++] = L->arg[i].mem; }
    L->dim = dim;
    for (i = 0; i < 3; i++) { L->offset[i] = off && i < (int)dim ? off[i] : 0; L->global[i] = g[i]; L->local[i] = l[i]; L->groups[i] = g[i] / l[i]; }
    return cmd_submit(e, CL_FALSE, out);
}

API(cl_int, clEnqueueTask, (cl_command_queue q, cl_kernel k, cl_uint n, const cl_event *wait, cl_event *out)) {
    size_t one = 1;
    cl_event e;
    cl_int s = rhea_clEnqueueNDRangeKernel(q, k, 1, NULL, &one, &one, n, wait, out ? out : &e);
    if (!s && !out) rhea_clReleaseEvent(e);
    if (!s && out) (*out)->type = CL_COMMAND_TASK;
    return s;
}

API(cl_int, clGetKernelSuggestedLocalWorkSizeKHR, (cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *off, const size_t *global, size_t *out)) {
    size_t g[3], l[3] = {1, 1, 1};
    int x, empty;
    (void)off;
    if (!ISOBJ(q, MAGIC_QUEUE)) return CL_INVALID_COMMAND_QUEUE;
    if (!ISOBJ(k, MAGIC_KERNEL)) return CL_INVALID_KERNEL;
    if ((x = prog_dev(k->prog, q->dev)) < 0 || k->index[x] < 0) return CL_INVALID_PROGRAM_EXECUTABLE;
    if (dim < 1 || dim > 3) return CL_INVALID_WORK_DIMENSION;
    if (!out) return CL_INVALID_VALUE;
    CHECK(nd_sizes(k, q->dev, x, dim, global, NULL, g, l, &empty));
    if (empty) return CL_INVALID_GLOBAL_WORK_SIZE;
    memcpy(out, l, dim * sizeof *out);
    return CL_SUCCESS;
}

/* ---- execution, on the thread of the queue ---- */

/* The address of the program-scope variables, which get their first values at the first launch. */
static cl_int prog_vars(Launch *l, cl_device_id d, uint64_t *addr) {
    cl_program p = l->kernel->prog;
    cl_int s = CL_SUCCESS;
    int i;
    pthread_mutex_lock(&p->lock);
    if (!l->build->vars) {
        cl_mem m = rhea_clCreateBuffer(p->ctx, CL_MEM_COPY_HOST_PTR, l->mod->nvars, l->mod->vars, &s);
        if (!s) s = mem_on(m, d, 1, addr);
        for (i = 0; i < l->mod->nfix && !s; i++) {
            uint64_t v;
            memcpy(&v, l->mod->vars + l->mod->fix[i], 8);
            v += *addr;
            s = d->ops->write(d, *addr + l->mod->fix[i], &v, 8);
        }
        if (!s) l->build->vars = m; else if (m) rhea_clReleaseMemObject(m);
    } else s = mem_on(l->build->vars, d, 1, addr);
    pthread_mutex_unlock(&p->lock);
    return s;
}

static cl_int prepare_kernel(cl_event e, cl_device_id d) { /* gives the buffers their places on the device, and writes the addresses */
    Launch *l = e->launch;
    const rh_Kernel *k = l->k;
    size_t *off = calloc((size_t)k->nparam + 1, sizeof *off);
    rh_Hidden h;
    cl_int s = CL_SUCCESS;
    size_t at = (size_t)k->localsize;
    int i;
    if (!off) return CL_OUT_OF_HOST_MEMORY;
    for (i = 0; i < k->nparam && !s; i++) {
        const rh_Param *p = &k->param[i];
        uint64_t addr = 0;
        if (!p->isptr) continue;
        if (p->as == RH_LOCAL) { at = (at + 127) & ~(size_t)127; addr = at; at += l->arg[i].local; }
        else if (p->image) s = img_on(l->arg[i].mem, d, p->access != 1, &addr);
        else if (l->arg[i].mem) s = mem_on(l->arg[i].mem, d, !(p->isconst || p->as == RH_CONSTANT || l->arg[i].mem->flags & CL_MEM_READ_ONLY), &addr);
        if (addr && p->as != RH_LOCAL) addr += l->arg[i].off;
        memcpy(l->block + p->off, &addr, 8);
    }
    for (i = 0; i < (int)l->nsvm && !s; i++) { uint64_t a; s = mem_on(e->mems[i], d, 1, &a); }
    free(off);
    memset(&h, 0, sizeof h);
    if (!s && l->mod->nvars) s = prog_vars(l, d, &h.vars);
    if (s) return s;
    l->localmem = at;
    for (i = 0; i < 3; i++) h.offset[i] = l->offset[i];
    h.work_dim = l->dim;
    h.printf_buf = (uint64_t)(uintptr_t)l->print; /* devices with their own memory replace it */
    memcpy(l->block + k->argsize, &h, sizeof h);
    if (l->print) { uint32_t v[2]; v[0] = 8; v[1] = (uint32_t)l->printsize; memcpy(l->print, v, 8); }
    return CL_SUCCESS;
}

static cl_int run_kernel(cl_event e, cl_device_id d) {
    Launch *l = e->launch;
    cl_int s = prepare_kernel(e, d);
    if (!s) s = d->ops->run(d, l);
    if (!s && l->print) print_buffer(l);
    if (!s && l->end) {
        pthread_mutex_lock(&G);
        e->time[2] = l->start; e->time[3] = l->end;
        pthread_mutex_unlock(&G);
    }
    return s;
}

/* Reads, writes, copies or fills a rectangle of up to three dimensions. */
static cl_int run_rect(cl_event e, cl_device_id d) {
    size_t y, z, n = e->region[0], rows = e->region[1], slices = e->region[2];
    uint64_t a, b = 0;
    int fill = e->type == CL_COMMAND_FILL_IMAGE, write = e->type == CL_COMMAND_WRITE_BUFFER_RECT || e->type == CL_COMMAND_WRITE_IMAGE;
    cl_int s = mem_on(e->mem, d, write || fill, &a);
    if (!s && e->mem2) s = mem_on(e->mem2, d, 1, &b);
    if (fill) e->r2 = e->r1;
    /* rows and slices without gaps become one long row */
    if (rows == 1) { rows = slices; slices = 1; e->r1.row = e->r1.slice; e->r2.row = e->r2.slice; }
    if (e->r1.row == n && e->r2.row == n) { n *= rows; rows = slices; slices = 1; e->r1.row = e->r1.slice; e->r2.row = e->r2.slice; if (e->r1.row == n && e->r2.row == n) { n *= rows; rows = 1; } }
    if (!s && !d->host && !fill && !e->mem2 && rows * slices > 1) { /* every transfer costs time: one for all, if there is not too much between the rows */
        size_t len = (slices - 1) * e->r1.slice + (rows - 1) * e->r1.row + n;
        char *t = len == n * rows * slices || (!write && len / 4 <= n * rows * slices) ? malloc(len) : NULL; /* others may write between the rows meanwhile */
        if (t) {
            if (!write) s = d->ops->read(d, t, a + e->r1.off, len);
            for (z = 0; z < slices && !s; z++) for (y = 0; y < rows; y++) {
                char *u = (char *)e->ptr + e->r2.off + z * e->r2.slice + y * e->r2.row, *v = t + z * e->r1.slice + y * e->r1.row;
                if (write) memcpy(v, u, n); else memcpy(u, v, n);
            }
            if (write && !s) s = d->ops->write(d, a + e->r1.off, t, len);
            free(t);
            return s;
        }
    }
    for (z = 0; z < slices && !s; z++) for (y = 0; y < rows && !s; y++) {
        size_t o1 = e->r1.off + z * e->r1.slice + y * e->r1.row, o2 = e->r2.off + z * e->r2.slice + y * e->r2.row;
        if (fill) s = d->ops->fill(d, a + o1, e->pattern, e->patsize, n);
        else if (e->mem2) s = d->ops->copy(d, b + o2, a + o1, n);
        else if (write) s = d->ops->write(d, a + o1, (char *)e->ptr + o2, n);
        else s = d->ops->read(d, (char *)e->ptr + o2, a + o1, n);
    }
    return s;
}

static cl_int command_run(cl_event e) {
    cl_device_id d = e->queue->dev;
    uint64_t a;
    cl_int s;
    cl_uint i;
    switch (e->type) {
    case CL_COMMAND_READ_BUFFER: if (!e->size) return CL_SUCCESS; if ((s = mem_part(e->mem, e->off, e->size, d, 0)) != 0) return s; return d->ops->read(d, e->ptr, mem_addr(e->mem, d) + e->off, e->size);
    case CL_COMMAND_WRITE_BUFFER: if (!e->size) return CL_SUCCESS; if ((s = mem_part(e->mem, e->off, e->size, d, 2)) != 0) return s; return d->ops->write(d, mem_addr(e->mem, d) + e->off, e->ptr, e->size);
    case CL_COMMAND_READ_BUFFER_RECT: case CL_COMMAND_WRITE_BUFFER_RECT: case CL_COMMAND_COPY_BUFFER_RECT:
    case CL_COMMAND_READ_IMAGE: case CL_COMMAND_WRITE_IMAGE: case CL_COMMAND_COPY_IMAGE: case CL_COMMAND_COPY_IMAGE_TO_BUFFER: case CL_COMMAND_COPY_BUFFER_TO_IMAGE: case CL_COMMAND_FILL_IMAGE: return run_rect(e, d);
    case CL_COMMAND_COPY_BUFFER:
        if (!e->size) return CL_SUCCESS;
        if ((s = mem_part(e->mem, e->off, e->size, d, 0)) != 0 || (s = mem_part(e->mem2, e->off2, e->size, d, 2)) != 0) return s;
        return d->ops->copy(d, mem_addr(e->mem2, d) + e->off2, mem_addr(e->mem, d) + e->off, e->size);
    case CL_COMMAND_FILL_BUFFER: if (!e->size) return CL_SUCCESS; if ((s = mem_part(e->mem, e->off, e->size, d, 2)) != 0) return s; return d->ops->fill(d, mem_addr(e->mem, d) + e->off, e->pattern, e->patsize, e->size);
    case CL_COMMAND_MAP_BUFFER: case CL_COMMAND_MAP_IMAGE: return mem_part(e->mem, e->off, e->size, NULL, e->mapflags & CL_MAP_WRITE_INVALIDATE_REGION && !e->mem->img ? 2 : 0);
    case CL_COMMAND_UNMAP_MEM_OBJECT: return e->mapflags & (CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION) ? mem_part(e->mem, e->off, e->size, NULL, 1) : CL_SUCCESS;
    case CL_COMMAND_SVM_FREE: case CL_COMMAND_SVM_MEMCPY: case CL_COMMAND_SVM_MEMFILL: case CL_COMMAND_SVM_MAP: case CL_COMMAND_SVM_UNMAP:
        return e->type == CL_COMMAND_SVM_FREE || e->type == CL_COMMAND_SVM_MAP || e->type == CL_COMMAND_SVM_UNMAP || e->size ? svm_run(e, d) : CL_SUCCESS;
    case CL_COMMAND_MIGRATE_MEM_OBJECTS: case CL_COMMAND_SVM_MIGRATE_MEM:
        for (i = 0; i < e->nmems; i++) if ((s = e->size & CL_MIGRATE_MEM_OBJECT_HOST ? mem_part(e->mems[i], 0, e->mems[i]->size, NULL, 0) : mem_on(e->mems[i], d, 0, &a)) != 0) return s;
        return CL_SUCCESS;
    case CL_COMMAND_NATIVE_KERNEL: e->native(e->ptr); return CL_SUCCESS;
    case CL_COMMAND_NDRANGE_KERNEL: case CL_COMMAND_TASK: return e->launch ? run_kernel(e, d) : CL_SUCCESS;
    }
    return CL_SUCCESS; /* markers and barriers */
}
