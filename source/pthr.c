// Bionic pthread objects on top of the SDK's pthreads. Same names as the base's
// reimpl/pthr.c, which searched a 1024-entry table on every lock.
//
// A 32-bit bionic mutex or cond is one word. Untouched ones hold a static
// initialiser (0, 0x4000 or 0x8000); once set up, ours holds a heap pointer.
#include "reimpl/pthr.h"

#include <errno.h>
#include <malloc.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>

#include "utils/logger.h"

#define IS_STATIC(v) ((uintptr_t)(v) < 0x10000)

static pthread_mutex_t *new_mutex(int kind) {
    pthread_mutex_t *m = malloc(sizeof(*m));
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, kind);
    int r = pthread_mutex_init(m, &a);
    pthread_mutexattr_destroy(&a);
    if (r) l_error("pthread_mutex_init failed: %d", r);
    return m;
}

static pthread_mutex_t *mutex_of(pthread_mutex_t_bionic *b) {
    pthread_mutex_t *cur = __atomic_load_n(&b->real_ptr, __ATOMIC_ACQUIRE);
    if (!IS_STATIC(cur)) return cur;
    int kind = (uintptr_t)cur == 0x4000 ? PTHREAD_MUTEX_RECURSIVE :
               (uintptr_t)cur == 0x8000 ? PTHREAD_MUTEX_ERRORCHECK : PTHREAD_MUTEX_NORMAL;
    pthread_mutex_t *m = new_mutex(kind);
    if (__atomic_compare_exchange_n(&b->real_ptr, &cur, m, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return m;
    pthread_mutex_destroy(m); // another thread was first
    free(m);
    return cur;
}

static pthread_cond_t *cond_of(pthread_cond_t_bionic *b) {
    pthread_cond_t *cur = __atomic_load_n(&b->real_ptr, __ATOMIC_ACQUIRE);
    if (!IS_STATIC(cur)) return cur;
    pthread_cond_t *c = malloc(sizeof(*c));
    pthread_cond_init(c, NULL);
    if (__atomic_compare_exchange_n(&b->real_ptr, &cur, c, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return c;
    pthread_cond_destroy(c);
    free(c);
    return cur;
}

int pthread_mutex_init_soloader(pthread_mutex_t_bionic *m, const pthread_mutexattr_t *attr) {
    int kind = PTHREAD_MUTEX_NORMAL;
    if (!m) return EINVAL;
    if (attr) pthread_mutexattr_gettype((pthread_mutexattr_t *)attr, &kind);
    m->real_ptr = new_mutex(kind);
    return 0;
}
int pthread_mutex_destroy_soloader(pthread_mutex_t_bionic *m) {
    if (!m || IS_STATIC(m->real_ptr)) return 0;
    int r = pthread_mutex_destroy(m->real_ptr);
    if (r == 0) {
        free(m->real_ptr);
        m->real_ptr = NULL;
    }
    return r;
}
int pthread_mutex_lock_soloader(pthread_mutex_t_bionic *m) { return m ? pthread_mutex_lock(mutex_of(m)) : EINVAL; }
int pthread_mutex_trylock_soloader(pthread_mutex_t_bionic *m) { return m ? pthread_mutex_trylock(mutex_of(m)) : EINVAL; }
int pthread_mutex_unlock_soloader(pthread_mutex_t_bionic *m) { return m ? pthread_mutex_unlock(mutex_of(m)) : EINVAL; }

int pthread_mutexattr_init_soloader(pthread_mutexattr_t *a) { return pthread_mutexattr_init(a); }
int pthread_mutexattr_settype_soloader(pthread_mutexattr_t *a, int type) { return pthread_mutexattr_settype(a, type); }
int pthread_mutexattr_destroy_soloader(pthread_mutexattr_t *a) { return pthread_mutexattr_destroy(a); }

int pthread_cond_init_soloader(pthread_cond_t_bionic *c, const pthread_condattr_t *attr) {
    if (!c) return EINVAL;
    c->real_ptr = malloc(sizeof(pthread_cond_t));
    return pthread_cond_init(c->real_ptr, NULL);
}
int pthread_cond_destroy_soloader(pthread_cond_t_bionic *c) {
    if (!c || IS_STATIC(c->real_ptr)) return 0;
    int r = pthread_cond_destroy(c->real_ptr);
    if (r == 0) {
        free(c->real_ptr);
        c->real_ptr = NULL;
    }
    return r;
}
int pthread_cond_signal_soloader(pthread_cond_t_bionic *c) { return pthread_cond_signal(cond_of(c)); }
int pthread_cond_broadcast_soloader(pthread_cond_t_bionic *c) { return pthread_cond_broadcast(cond_of(c)); }
int pthread_cond_wait_soloader(pthread_cond_t_bionic *c, pthread_mutex_t_bionic *m) {
    return pthread_cond_wait(cond_of(c), mutex_of(m));
}
int pthread_cond_timedwait_soloader(pthread_cond_t_bionic *c, pthread_mutex_t_bionic *m, struct timespec *abstime) {
    return pthread_cond_timedwait(cond_of(c), mutex_of(m), abstime);
}
int pthread_condattr_init_soloader(pthread_condattr_t *a) { return pthread_condattr_init(a); }
int pthread_condattr_destroy_soloader(pthread_condattr_t *a) { return pthread_condattr_destroy(a); }

// Attributes: keep the bionic struct as plain data, build the real one at create.
#define ATTR_MAGIC 0x42424242
int pthread_attr_init_soloader(pthread_attr_t_bionic *a) {
    memset(a, 0, sizeof(*a));
    a->magic = ATTR_MAGIC;
    return 0;
}
int pthread_attr_destroy_soloader(pthread_attr_t_bionic *a) { return 0; }
int pthread_attr_setdetachstate_soloader(pthread_attr_t_bionic *a, int state) {
    a->sched_policy = state; // bionic: 0 joinable, 1 detached
    return 0;
}
int pthread_attr_setstacksize_soloader(pthread_attr_t_bionic *a, size_t size) {
    a->stack_size = size;
    return 0;
}
int pthread_create_soloader(pthread_t *thread, const pthread_attr_t_bionic *attr, void *(*start)(void *), void *param) {
    size_t stack = 1024 * 1024; // Android's default for a 32-bit process
    int detached = 0;
    if (attr && attr->magic == ATTR_MAGIC) {
        if (attr->stack_size) stack = attr->stack_size;
        detached = attr->sched_policy;
    }
    if (stack < 128 * 1024) stack = 128 * 1024;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, stack);
    pthread_attr_setdetachstate(&a, detached ? PTHREAD_CREATE_DETACHED : PTHREAD_CREATE_JOINABLE);
    int r = pthread_create(thread, &a, start, param);
    pthread_attr_destroy(&a);
    l_info("pthread_create(start %p, stack %u KB, %s): %d", start, (unsigned)(stack / 1024),
           detached ? "detached" : "joinable", r);
    return r;
}

int pthread_join_soloader(pthread_t t, void **v) { return pthread_join(t, v); }
int pthread_detach_soloader(pthread_t t) { return pthread_detach(t); }
int pthread_kill_soloader(pthread_t t, int sig) { return pthread_kill(t, sig); }
int pthread_equal_soloader(pthread_t a, pthread_t b) { return a == b; }
pthread_t pthread_self_soloader() { return pthread_self(); }
int pthread_getschedparam_soloader(pthread_t t, int *p, struct sched_param *s) { return pthread_getschedparam(t, p, s); }
int pthread_setschedparam_soloader(pthread_t t, int p, const struct sched_param *s) { return pthread_setschedparam(t, p, s); }
int pthread_setname_np_soloader(pthread_t t, const char *name) { return 0; }

// 0: not run, 1: running, 2: done. Late callers must wait for the first one.
int pthread_once_soloader(volatile int *once, void (*init)(void)) {
    int expected = 0;
    if (__atomic_compare_exchange_n(once, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        init();
        __atomic_store_n(once, 2, __ATOMIC_RELEASE);
    } else {
        while (__atomic_load_n(once, __ATOMIC_ACQUIRE) != 2) sceKernelDelayThread(100);
    }
    return 0;
}

// The engine imports no semaphores; the base's import table still names them.
int sem_init_soloader(int *s, int shared, unsigned int v) { l_error("sem_init: not provided"); return -1; }
int sem_destroy_soloader(int *s) { return -1; }
int sem_getvalue_soloader(int *s, int *v) { return -1; }
int sem_post_soloader(int *s) { return -1; }
int sem_timedwait_soloader(int *s, const struct timespec *t) { return -1; }
int sem_trywait_soloader(int *s) { return -1; }
int sem_wait_soloader(int *s) { return -1; }
