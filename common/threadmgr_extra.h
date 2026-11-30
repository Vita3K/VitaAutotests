// Thread manager calls and constants that the vitasdk headers lack
#pragma once

#include <psp2/kernel/threadmgr.h>
#include <psp2/types.h>

// Thread priorities. Games may use SCE_KERNEL_HIGHEST_PRIORITY_USER to
// SCE_KERNEL_LOWEST_PRIORITY_USER. SCE_KERNEL_DEFAULT_PRIORITY_USER stands for the process's
// default priority, which is SCE_KERNEL_DEFAULT_PRIORITY_GAME_APP for a game, and an offset can be
// added to it or taken from it.
#ifndef SCE_KERNEL_HIGHEST_PRIORITY_USER
#define SCE_KERNEL_HIGHEST_PRIORITY_USER 64
#endif
#ifndef SCE_KERNEL_LOWEST_PRIORITY_USER
#define SCE_KERNEL_LOWEST_PRIORITY_USER 191
#endif
#ifndef SCE_KERNEL_DEFAULT_PRIORITY
#define SCE_KERNEL_DEFAULT_PRIORITY ((SceInt32)0x10000100)
#endif
#ifndef SCE_KERNEL_DEFAULT_PRIORITY_GAME_APP
#define SCE_KERNEL_DEFAULT_PRIORITY_GAME_APP 160
#endif
#ifndef SCE_KERNEL_DEFAULT_PRIORITY_USER
#define SCE_KERNEL_DEFAULT_PRIORITY_USER SCE_KERNEL_DEFAULT_PRIORITY
#endif

// The stack size of a process's main thread by default
#ifndef SCE_KERNEL_THREAD_STACK_SIZE_DEFAULT_USER_MAIN
#define SCE_KERNEL_THREAD_STACK_SIZE_DEFAULT_USER_MAIN SCE_KERNEL_256KiB
#endif

// The size of the thread specific data area, as the Vita Development Wiki calls it, which ends
// where TPIDRURO points and holds the TLS slots
#ifndef SCE_KERNEL_TLS_SIZE
#define SCE_KERNEL_TLS_SIZE 0x800
#endif

// Thread attributes, which the Vita Development Wiki calls SCE_KERNEL_THREAD_ATTR_NOUSE_VFP and
// SCE_KERNEL_THREAD_ATTR_VM. The ForVM calls only take threads with THREAD_ATTR_VM.
#define THREAD_ATTR_NOUSE_VFP 0x01000000
#define THREAD_ATTR_VM 0x04000000

// The thread ID that registers a thread event handler for every thread of the process
#ifndef SCE_KERNEL_THREAD_ID_PROCESS_ALL_ID
#define SCE_KERNEL_THREAD_ID_PROCESS_ALL_ID 0x10027
#endif

// Lets the owner lock a lightweight mutex or a rwlock more than once, like
// SCE_KERNEL_MUTEX_ATTR_RECURSIVE for a mutex
#define LW_MUTEX_ATTR_RECURSIVE 0x2
#define RW_LOCK_ATTR_RECURSIVE 0x2

// Message pipe memory type, 0x40 is what games pass
#define MSG_PIPE_TYPE_USER 0x40

#define MSG_PIPE_MODE_ASAP 0x0
#define MSG_PIPE_MODE_FULL 0x1

#define MSG_PIPE_MODE_DONT_REMOVE 0x100

// Queues a message pipe's waiting receivers by priority instead of in arrival order
#define MSG_PIPE_ATTR_RECEIVE_PRIO 0x2

// The event bit a timer sets when its event fires
#define EVENT_TIMER 0x8000

// Timer event types: set the timer's event when the time comes, or wake its waiters without
// leaving it set
#define TIMER_TYPE_SET_EVENT 0
#define TIMER_TYPE_PULSE_EVENT 1

SceUID sceKernelCreateSimpleEvent(const char *name, SceUInt32 attr, SceUInt32 init_pattern, const void *opt);
SceInt32 sceKernelDeleteSimpleEvent(SceUID id);
SceInt32 sceKernelSetEvent(SceUID id, SceUInt32 pattern, SceUInt64 user_data);
SceInt32 sceKernelPulseEvent(SceUID id, SceUInt32 pattern, SceUInt64 user_data);
SceInt32 sceKernelGetEventPattern(SceUID id, SceUInt32 *pattern);
SceInt32 sceKernelClearEvent(SceUID id, SceUInt32 clear_pattern);
SceInt32 sceKernelPollEvent(SceUID id, SceUInt32 pattern, SceUInt32 *result, SceUInt64 *user_data);
SceInt32 sceKernelWaitEvent(SceUID id, SceUInt32 pattern, SceUInt32 *result, SceUInt64 *user_data, SceUInt32 *timeout);

// Returns the class of uid, or an error. The vitasdk declaration returns an enum of the PSP
// classes, which the compiler assumes is never negative, so this declares the call again as
// returning SceInt32.
SceInt32 get_uid_class(SceUID uid) __asm__("sceKernelGetThreadmgrUIDClass");

SceInt32 sceKernelGetCondInfo(SceUID id, SceKernelCondInfo *info);

// What sceKernelGetMutexInfo fills. The vitasdk SceKernelMutexInfo lacks ceilingPriority.
typedef struct MutexInfo {
    SceSize size;
    SceUID mutexId;
    char name[32];
    SceUInt32 attr;
    SceInt32 initCount;
    SceInt32 currentCount;
    SceUID currentOwnerId;
    SceUInt32 numWaitThreads;
    SceInt32 ceilingPriority;
} MutexInfo;

// What sceKernelGetCallbackInfo fills. The vitasdk SceKernelCallbackInfo lacks attr and notifyId,
// so its size is wrong.
typedef struct CallbackInfo {
    SceSize size;
    SceUID callbackId;
    char name[32];
    SceUInt32 attr;
    SceUID threadId;
    SceKernelCallbackFunction callback;
    SceUID notifyId;
    SceInt32 notifyCount;
    SceInt32 notifyArg;
    void *common;
} CallbackInfo;

SceInt32 sceKernelCancelEventFlag(SceUID id, SceUInt32 set_pattern, SceUInt32 *num_wait_threads);

// Simple event bits a game may set, in its 0xFF000000 range. The other bits are system events, like
// the create event 0x4 that every new event starts with, and setting them fails.
#define EVENT_BIT_A 0x01000000
#define EVENT_BIT_B 0x02000000
#define EVENT_BIT_C 0x04000000
#define EVENT_BIT_D 0x08000000

// The system event a simple event reports to its waiters when it is deleted
#define EVENT_DELETE 0x8

// Event object attributes, for simple events and timers
#define EVENT_ATTR_MANUAL_RESET 0x0
#define EVENT_ATTR_AUTO_RESET 0x100

#define EVENT_WAIT_MODE_OR 0x1
#define EVENT_WAIT_MODE_AND 0x2

typedef struct WaitEvent {
    SceUID eventId;
    SceUInt32 eventPattern;
} WaitEvent;

typedef struct ResultEvent {
    SceUID eventId;
    SceInt32 result;
    SceUInt32 resultPattern;
    SceInt32 reserved;
    SceUInt64 userData;
} ResultEvent;

typedef struct MsgPipeVector {
    void *base;
    SceSize size;
} MsgPipeVector;

SceInt32 sceKernelWaitMultipleEvents(WaitEvent *events, SceUInt32 count, SceUInt32 mode, ResultEvent *results, SceUInt32 *timeout);
SceInt32 sceKernelWaitMultipleEventsCB(WaitEvent *events, SceUInt32 count, SceUInt32 mode, ResultEvent *results, SceUInt32 *timeout);
SceInt32 sceKernelRegisterCallbackToEvent(SceUID event_id, SceUID callback_id);
SceInt32 sceKernelSendMsgPipeVector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, SceUInt32 mode, SceSize *result, SceUInt32 *timeout);
SceInt32 sceKernelReceiveMsgPipeVector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, SceUInt32 mode, SceSize *result, SceUInt32 *timeout);

SceUID sceKernelCreateTimer(const char *name, SceUInt32 attr, const void *opt);
SceInt32 sceKernelCancelTimer(SceUID id, SceUInt32 *num_wait_threads);
SceUInt64 sceKernelGetTimerBaseWide(SceUID id);
SceInt32 sceKernelStartTimer(SceUID id);
SceInt32 sceKernelStopTimer(SceUID id);
SceUInt64 sceKernelGetTimerTimeWide(SceUID id);
SceUInt64 sceKernelSetTimerTimeWide(SceUID id, SceUInt64 time);
SceInt32 sceKernelSetTimerEvent(SceUID id, SceInt32 type, SceUInt64 *interval, SceInt32 repeat);

SceInt32 sceKernelLockLwMutexCB(SceKernelLwMutexWork *work, SceInt32 count, SceUInt32 *timeout);
SceInt32 sceKernelUnlockLwMutex2(SceKernelLwMutexWork *work, SceInt32 count);

// What sceKernelGetLwMutexInfo and sceKernelGetLwMutexInfoById fill
typedef struct LwMutexInfo {
    SceSize size;
    SceUID uid;
    char name[32];
    SceUInt32 attr;
    SceKernelLwMutexWork *work;
    SceInt32 initCount;
    SceInt32 currentCount;
    SceUID currentOwnerId;
    SceUInt32 numWaitThreads;
} LwMutexInfo;

SceInt32 sceKernelGetLwMutexInfo(SceKernelLwMutexWork *work, LwMutexInfo *info);
SceInt32 sceKernelGetLwMutexInfoById(SceUID id, LwMutexInfo *info);

// What sceKernelGetLwCondInfo and sceKernelGetLwCondInfoById fill
typedef struct LwCondInfo {
    SceSize size;
    SceUID uid;
    char name[32];
    SceUInt32 attr;
    SceKernelLwCondWork *work;
    SceKernelLwMutexWork *lwMutex;
    SceUInt32 numWaitThreads;
} LwCondInfo;

SceInt32 sceKernelGetLwCondInfo(SceKernelLwCondWork *work, LwCondInfo *info);
SceInt32 sceKernelGetLwCondInfoById(SceUID id, LwCondInfo *info);

SceInt32 sceKernelCancelRWLock(SceUID id, SceUInt32 *num_read_waiters, SceUInt32 *num_write_waiters, SceInt32 flag);

SceUID sceKernelOpenEventFlag(const char *name);
SceInt32 sceKernelCloseEventFlag(SceUID id);
SceUID sceKernelOpenMsgPipe(const char *name);
SceInt32 sceKernelCloseMsgPipe(SceUID id);
SceUID sceKernelOpenSimpleEvent(const char *name);
SceInt32 sceKernelCloseSimpleEvent(SceUID id);
SceUID sceKernelOpenTimer(const char *name);
SceInt32 sceKernelCloseTimer(SceUID id);
SceInt32 sceKernelDeleteTimer(SceUID id);

// What sceKernelGetEventInfo fills, for simple events and timers
typedef struct EventInfo {
    SceSize size;
    SceUID eventId;
    char name[32];
    SceUInt32 attr;
    SceUInt32 eventPattern;
    SceUInt64 userData;
    SceUInt32 numWaitThreads;
    SceInt32 reserved;
} EventInfo;

SceInt32 sceKernelGetEventInfo(SceUID id, EventInfo *info);
SceInt32 sceKernelWaitEventCB(SceUID id, SceUInt32 pattern, SceUInt32 *result, SceUInt64 *user_data, SceUInt32 *timeout);
SceInt32 sceKernelCancelEvent(SceUID id, SceUInt32 *num_wait_threads);

// What sceKernelGetTimerInfo fills
typedef struct TimerInfo {
    SceSize size;
    SceUID timerId;
    char name[32];
    SceUInt32 attr;
    SceInt32 active;
    SceKernelSysClock baseTime;
    SceKernelSysClock currentTime;
    SceKernelSysClock schedule;
    SceKernelSysClock interval;
    SceInt32 type;
    SceInt32 repeat;
    SceUInt32 numWaitThreads;
    SceInt32 reserved;
} TimerInfo;

SceInt32 sceKernelGetTimerInfo(SceUID id, TimerInfo *info);
SceInt32 sceKernelGetTimerTime(SceUID id, SceKernelSysClock *clock);
SceInt32 sceKernelSetTimerTime(SceUID id, SceKernelSysClock *clock);
SceInt32 sceKernelGetTimerBase(SceUID id, SceKernelSysClock *base);
SceInt32 sceKernelGetTimerEventRemainingTime(SceUID id, SceKernelSysClock *remaining);

// What sceKernelGetThreadInfo reports as the wait type. Waits that run callbacks add WAIT_TYPE_CB.
#define WAIT_TYPE_DELAY 0x1
#define WAIT_TYPE_THREAD_END 0x2
#define WAIT_TYPE_SIGNAL 0x4
#define WAIT_TYPE_EVENT_FLAG 0x10
#define WAIT_TYPE_SEMA 0x20
#define WAIT_TYPE_MUTEX 0x40
#define WAIT_TYPE_RW_LOCK 0x80
#define WAIT_TYPE_COND 0x100
// A condition waiter that was signaled and waits to lock the mutex again
#define WAIT_TYPE_COND_MUTEX 0x200
#define WAIT_TYPE_EVENT 0x10000
#define WAIT_TYPE_MP_EVENTS 0x20000
#define WAIT_TYPE_MSG_PIPE 0x40000
#define WAIT_TYPE_LW_MUTEX 0x100000
#define WAIT_TYPE_LW_COND 0x200000
#define WAIT_TYPE_LW_COND_MUTEX 0x400000
#define WAIT_TYPE_CB 0x80000000

SceInt32 sceKernelWaitLwCondCB(SceKernelLwCondWork *work, SceUInt32 *timeout);
SceInt32 sceKernelSendMsgPipeVectorCB(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, SceUInt32 mode, SceSize *result, SceUInt32 *timeout);
SceInt32 sceKernelReceiveMsgPipeVectorCB(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, SceUInt32 mode, SceSize *result, SceUInt32 *timeout);

// Which callbacks registered to an event a notification reaches: all of them, or only those of the
// threads it wakes
#define EVENT_ATTR_NOTIFY_CB_ALL 0x0
#define EVENT_ATTR_NOTIFY_CB_WAKEUP_ONLY 0x800

SceInt32 sceKernelSetEventWithNotifyCallback(SceUID id, SceUInt32 pattern, SceUInt64 user_data, SceInt32 notify_arg);
SceInt32 sceKernelPulseEventWithNotifyCallback(SceUID id, SceUInt32 pattern, SceUInt64 user_data, SceInt32 notify_arg);
SceInt32 sceKernelUnregisterCallbackFromEvent(SceUID event_id, SceUID callback_id);
SceInt32 sceKernelUnregisterCallbackFromEventAll(SceUID event_id);

// A message pipe call that returns at once and reports its end later as an event of the pipe
#define MSG_PIPE_MODE_DONT_WAIT 0x10

// The events a message pipe reports for a send and for a receive that didn't wait
#define EVENT_IN 0x1
#define EVENT_OUT 0x2

// Cancels the waits on a simple event, then sets set_pattern on it with user_data
SceInt32 sceKernelCancelEventWithSetPattern(SceUID id, SceUInt32 set_pattern, SceUInt64 user_data, SceUInt32 *num_wait_threads);

// Send and receive a message pipe vector without waiting
SceInt32 sceKernelTrySendMsgPipeVector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, SceUInt32 mode, SceSize *result);
SceInt32 sceKernelTryReceiveMsgPipeVector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, SceUInt32 mode, SceSize *result);

// Returns the VFP exception setting of the calling thread, which sceKernelChangeThreadVfpException changes
SceInt32 sceKernelGetCurrentThreadVfpException(void);

// Waits for a thread signal like sceKernelWaitSignal, running callbacks
int sceKernelWaitSignalCB(SceUInt32 unk0, SceUInt32 delay, SceUInt32 *timeout);

// What sceKernelGetThreadContextForVM fills: a thread's CPU registers, TPIDRURW and three more words
typedef struct ThreadCpuRegisters {
    SceSize size;
    SceUInt32 cpsr;
    SceUInt32 reg[16];
    SceUInt32 tpidrurw;
    SceUInt32 teehbr;
    SceUInt32 sb;
    SceUInt32 st;
} ThreadCpuRegisters;

// And its VFP registers, s0 to s63 as words
typedef struct ThreadVfpRegisters {
    SceSize size;
    SceUInt32 fpscr;
    SceUInt32 reg[64];
} ThreadVfpRegisters;

// Variants of sceKernelDelayThread and sceKernelDelayThreadCB with 200 in their names
int sceKernelDelayThread200(SceUInt32 delay);
int sceKernelDelayThreadCB200(SceUInt32 delay);

// Another call that returns a thread's CPU affinity mask
SceInt32 sceKernelGetThreadCpuAffinityMask2(SceUID thid);

// Reads the registers of a thread that isn't running
int sceKernelGetThreadContextForVM(SceUID thid, ThreadCpuRegisters *cpu, ThreadVfpRegisters *vfp);

// Suspend and resume a thread for sceKernelGetThreadContextForVM
int sceKernelSuspendThreadForVM(SceUID thid);
int sceKernelResumeThreadForVM(SceUID thid);

// Calls sceKernelGetThreadRunStatus with the struct as the first argument and no thread ID, where
// the vitasdk declaration takes a thread ID first
SceInt32 get_thread_run_status(SceKernelThreadRunStatus *status) __asm__("sceKernelGetThreadRunStatus");

// Returns the ID of the process that created the openable message pipe with this name
SceInt32 sceKernelGetMsgPipeCreatorId(const char *name);

// Returns 0 when the caller may wait, or an error when it can't
SceInt32 sceKernelCheckWaitableStatus(void);

// Older exports of calls the vitasdk headers have, which behave like the current ones
SceInt32 sceKernelWaitThreadEnd_089(SceUID thid, SceInt32 *stat, SceUInt32 *timeout);
SceInt32 sceKernelWaitThreadEndCB_089(SceUID thid, SceInt32 *stat, SceUInt32 *timeout);
SceUID sceKernelOpenMutex_089(const char *name);
SceInt32 sceKernelCloseMutex_089(SceUID id);
