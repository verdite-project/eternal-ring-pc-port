/* The host's lock, condition and thread, as the sound's own threads need them: Windows' own or pthreads. */
#ifndef PORT_AUDIO_SOUND_THREAD_H
#define PORT_AUDIO_SOUND_THREAD_H

#ifdef _WIN32
#include <process.h>
#include <windows.h>
typedef SRWLOCK SoundLock;
typedef CONDITION_VARIABLE SoundCondition;
typedef HANDLE SoundThread;
#define SOUND_LOCK_INIT SRWLOCK_INIT
#define SOUND_CONDITION_INIT CONDITION_VARIABLE_INIT
#define SOUND_THREAD_FUNCTION(name, argument) static unsigned __stdcall name(void *argument)
#define SOUND_THREAD_END return 0
static inline void sound_lock(SoundLock *lock) {
    AcquireSRWLockExclusive(lock);
}
static inline void sound_unlock(SoundLock *lock) {
    ReleaseSRWLockExclusive(lock);
}
static inline void sound_wait(SoundCondition *condition, SoundLock *lock) {
    SleepConditionVariableSRW(condition, lock, INFINITE, 0);
}
static inline void sound_wake(SoundCondition *condition) {
    WakeAllConditionVariable(condition);
}
/* (not Windows' CreateThread: the EE kernel's, which the game calls, has the same name) */
static inline int sound_thread_start(SoundThread *thread, unsigned(__stdcall *function)(void *), void *argument) {
    *thread = (HANDLE)_beginthreadex(NULL, 0, function, argument, 0, NULL);
    return *thread != NULL;
}
static inline void sound_thread_join(SoundThread thread) {
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
}
#else
#include <pthread.h>
typedef pthread_mutex_t SoundLock;
typedef pthread_cond_t SoundCondition;
typedef pthread_t SoundThread;
#define SOUND_LOCK_INIT PTHREAD_MUTEX_INITIALIZER
#define SOUND_CONDITION_INIT PTHREAD_COND_INITIALIZER
#define SOUND_THREAD_FUNCTION(name, argument) static void *name(void *argument)
#define SOUND_THREAD_END return NULL
static inline void sound_lock(SoundLock *lock) {
    pthread_mutex_lock(lock);
}
static inline void sound_unlock(SoundLock *lock) {
    pthread_mutex_unlock(lock);
}
static inline void sound_wait(SoundCondition *condition, SoundLock *lock) {
    pthread_cond_wait(condition, lock);
}
static inline void sound_wake(SoundCondition *condition) {
    pthread_cond_broadcast(condition);
}
static inline int sound_thread_start(SoundThread *thread, void *(*function)(void *), void *argument) {
    return pthread_create(thread, NULL, function, argument) == 0;
}
static inline void sound_thread_join(SoundThread thread) {
    pthread_join(thread, NULL);
}
#endif

#endif
