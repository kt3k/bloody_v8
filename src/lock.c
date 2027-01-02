/* `Lock`: see shim.h. */
#include "shim.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

_Static_assert(sizeof(Lock) == sizeof(SRWLOCK), "a `Lock` is an `SRWLOCK`");

void lock_init(Lock *self) { InitializeSRWLock((SRWLOCK *)self); }
void lock_destroy(Lock *self) { (void)self; }
void lock_acquire(Lock *self) { AcquireSRWLockExclusive((SRWLOCK *)self); }
void lock_release(Lock *self) { ReleaseSRWLockExclusive((SRWLOCK *)self); }

#else

void lock_init(Lock *self) {
  if (pthread_mutex_init(self, NULL)) abort();
}
void lock_destroy(Lock *self) { pthread_mutex_destroy(self); }
void lock_acquire(Lock *self) { pthread_mutex_lock(self); }
void lock_release(Lock *self) { pthread_mutex_unlock(self); }

#endif
