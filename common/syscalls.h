// The kernel calls behind some libkernel exports, called directly with the argument blocks libkernel
// builds for them. Each is declared under its own name with an asm label, since the vitasdk headers
// declare some of these symbols with other arguments.
#pragma once

#include <psp2/kernel/threadmgr.h>
#include <psp2/types.h>
#include "threadmgr_extra.h"

// Waits: {the result pattern pointer, the timeout pointer}
typedef struct WaitEventFlagBlock {
    SceUInt32 *result_pattern;
    SceUInt32 *timeout;
} WaitEventFlagBlock;

// Waits on a simple event: {the user data pointer, the timeout pointer}
typedef struct WaitEventBlock {
    SceUInt64 *user_data;
    SceUInt32 *timeout;
} WaitEventBlock;

SceInt32 syscall_wait_event_flag(SceUID id, SceUInt32 pattern, SceUInt32 mode, const WaitEventFlagBlock *block) __asm__("_sceKernelWaitEventFlag");
SceInt32 syscall_wait_event_flag_cb(SceUID id, SceUInt32 pattern, SceUInt32 mode, const WaitEventFlagBlock *block) __asm__("_sceKernelWaitEventFlagCB");
SceInt32 syscall_wait_event(SceUID id, SceUInt32 pattern, SceUInt32 *result, const WaitEventBlock *block) __asm__("_sceKernelWaitEvent");
SceInt32 syscall_wait_event_cb(SceUID id, SceUInt32 pattern, SceUInt32 *result, const WaitEventBlock *block) __asm__("_sceKernelWaitEventCB");

// Lightweight mutex lock, the last argument says whether callbacks run during the wait
SceInt32 syscall_lock_lw_mutex(SceKernelLwMutexWork *work, SceInt32 count, SceUInt32 *timeout, SceInt32 callbacks) __asm__("_sceKernelLockLwMutex");
// Lightweight mutex unlock
SceInt32 syscall_unlock_lw_mutex(SceKernelLwMutexWork *work, SceInt32 count) __asm__("_sceKernelUnlockLwMutex");
// Lightweight condition signal to one thread
SceInt32 syscall_signal_lw_cond_to(SceKernelLwCondWork *work, SceUID thread) __asm__("_sceKernelSignalLwCondTo");
// The address of the process timer registers
SceInt32 syscall_get_timer5_reg(void **registers) __asm__("_sceKernelGetTimer5Reg");

// Module calls: {flags, the option pointer, the status pointer}
typedef struct ModuleCallBlock {
    SceUInt32 flags;
    const void *opt;
    int *status;
} ModuleCallBlock;

SceUID syscall_load_start_module(const char *path, SceSize args, const void *argp, const ModuleCallBlock *block) __asm__("_sceKernelLoadStartModule");
SceInt32 syscall_start_module(SceUID module, SceSize args, const void *argp, const ModuleCallBlock *block) __asm__("_sceKernelStartModule");
SceInt32 syscall_stop_module(SceUID module, SceSize args, const void *argp, const ModuleCallBlock *block) __asm__("_sceKernelStopModule");
SceInt32 syscall_stop_unload_module(SceUID module, SceSize args, const void *argp, const ModuleCallBlock *block) __asm__("_sceKernelStopUnloadModule");
SceUID syscall_open_module(const char *path, SceSize args, const void *argp, const ModuleCallBlock *block) __asm__("_sceKernelOpenModule");
SceInt32 syscall_close_module(SceUID module, SceSize args, const void *argp, const ModuleCallBlock *block) __asm__("_sceKernelCloseModule");

// File calls. The option blocks libkernel passes are never filled in.
typedef struct IoOptBlock {
    SceUInt32 words[5];
} IoOptBlock;

// A 64 bit file offset as two words
typedef struct IoOffsetBlock {
    SceUInt32 low;
    SceUInt32 high;
} IoOffsetBlock;

// sceIoDevctl and sceIoIoctl: {the input length, the output buffer, the output length}
typedef struct IoControlBlock {
    SceSize in_length;
    void *out;
    SceSize out_length;
} IoControlBlock;

SceInt32 syscall_io_remove(const char *path, const IoOptBlock *opt) __asm__("_sceIoRemove");
SceInt32 syscall_io_rename(const char *old_path, const char *new_path, const IoOptBlock *opt) __asm__("_sceIoRename");
SceInt32 syscall_io_mkdir(const char *path, SceMode mode, const IoOptBlock *opt) __asm__("_sceIoMkdir");
SceInt32 syscall_io_rmdir(const char *path, const IoOptBlock *opt) __asm__("_sceIoRmdir");
SceInt32 syscall_io_sync(const char *device, SceUInt32 flag, const IoOptBlock *opt) __asm__("_sceIoSync");
SceSSize syscall_io_pread(SceUID fd, void *buf, SceSize size, const IoOffsetBlock *offset) __asm__("_sceIoPread");
SceSSize syscall_io_pwrite(SceUID fd, const void *buf, SceSize size, const IoOffsetBlock *offset) __asm__("_sceIoPwrite");
SceInt32 syscall_io_devctl(const char *device, SceInt32 cmd, const void *in, const IoControlBlock *block) __asm__("_sceIoDevctl");
SceInt32 syscall_io_ioctl(SceUID fd, SceInt32 cmd, const void *in, const IoControlBlock *block) __asm__("_sceIoIoctl");


// The addresses libkernel registers once at process start: {size 0x1C, the thread exit, thread
// exit and delete and callback exit entries, the thread entry call function, the process time base
// pointer, the pm user enable pointer}
typedef struct LibkernelAddressesBlock {
    SceUInt32 size;
    void *addresses[6];
} LibkernelAddressesBlock;

SceInt32 syscall_register_libkernel_addresses(const LibkernelAddressesBlock *block) __asm__("_sceKernelRegisterLibkernelAddresses");

// Backtrace options: {the count pointer, the mode, two reserved words}
typedef struct BacktraceBlock {
    SceUInt32 *count;
    SceInt32 mode;
    SceUInt32 reserved[2];
} BacktraceBlock;

SceInt32 syscall_backtrace(SceUID thread, void *frames, SceSize size, const BacktraceBlock *block) __asm__("_sceKernelBacktrace");
// The libkernel exports over it, which the vitasdk headers lack
SceInt32 sceKernelBacktrace(SceUID thread, void *frames, SceSize size, SceUInt32 *count, SceInt32 mode);
SceInt32 sceKernelBacktraceSelf(void *frames, SceSize size, SceUInt32 *count, SceUInt32 flags);

// Timer calls. The interval and the outputs are pointers to 64 bit clocks, and the type goes in as int.
SceInt32 syscall_set_timer_event(SceUID timer, SceInt32 type, const SceUInt64 *interval, SceInt32 repeat) __asm__("_sceKernelSetTimerEvent");
SceInt32 syscall_get_timer_time(SceUID timer, SceUInt64 *time) __asm__("_sceKernelGetTimerTime");
SceInt32 syscall_get_timer_base(SceUID timer, SceUInt64 *base) __asm__("_sceKernelGetTimerBase");
SceInt32 syscall_get_timer_event_remaining_time(SceUID timer, SceUInt64 *remaining) __asm__("_sceKernelGetTimerEventRemainingTime");
SceInt32 syscall_cancel_timer(SceUID timer, SceUInt32 *count) __asm__("_sceKernelCancelTimer");

// Message pipe waits: {the mode, the result pointer, the timeout pointer, an unused word}
typedef struct MsgPipeWaitBlock {
    SceUInt32 mode;
    SceSize *result;
    SceUInt32 *timeout;
    SceUInt32 unused;
} MsgPipeWaitBlock;

// Message pipe calls that don't wait: {the mode, the result pointer, two unused words}
typedef struct MsgPipeTryBlock {
    SceUInt32 mode;
    SceSize *result;
    SceUInt32 unused[2];
} MsgPipeTryBlock;

SceInt32 syscall_send_msg_pipe_vector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const MsgPipeWaitBlock *block) __asm__("_sceKernelSendMsgPipeVector");
SceInt32 syscall_send_msg_pipe_vector_cb(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const MsgPipeWaitBlock *block) __asm__("_sceKernelSendMsgPipeVectorCB");
SceInt32 syscall_try_send_msg_pipe_vector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const MsgPipeTryBlock *block) __asm__("_sceKernelTrySendMsgPipeVector");
SceInt32 syscall_receive_msg_pipe_vector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const MsgPipeWaitBlock *block) __asm__("_sceKernelReceiveMsgPipeVector");
SceInt32 syscall_receive_msg_pipe_vector_cb(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const MsgPipeWaitBlock *block) __asm__("_sceKernelReceiveMsgPipeVectorCB");
SceInt32 syscall_try_receive_msg_pipe_vector(SceUID id, const MsgPipeVector *vectors, SceUInt32 count, const MsgPipeTryBlock *block) __asm__("_sceKernelTryReceiveMsgPipeVector");


// Message pipe create: {the size, the option pointer, the caller's return address, an unused word}
typedef struct MsgPipeCreateBlock {
    SceSize size;
    const void *opt;
    const void *lr;
    SceUInt32 reserved;
} MsgPipeCreateBlock;

// The message pipe create option, five words with its size first
typedef struct MsgPipeCreateOpt {
    SceUInt32 words[5];
} MsgPipeCreateOpt;

SceUID syscall_create_msg_pipe(const char *name, int type, SceUInt32 attr, const MsgPipeCreateBlock *block) __asm__("_sceKernelCreateMsgPipeWithLR");

// Info calls: {the size of the info buffer, a reserved word}
typedef struct InfoSizeBlock {
    SceSize size;
    SceUInt32 reserved;
} InfoSizeBlock;

SceInt32 syscall_get_thread_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetThreadInfo");
SceInt32 syscall_get_timer_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetTimerInfo");
// The other thread manager info calls, each with its own size block
SceInt32 syscall_get_sema_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetSemaInfo");
SceInt32 syscall_get_mutex_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetMutexInfo");
SceInt32 syscall_get_cond_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetCondInfo");
SceInt32 syscall_get_event_flag_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetEventFlagInfo");
SceInt32 syscall_get_event_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetEventInfo");
SceInt32 syscall_get_callback_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetCallbackInfo");
SceInt32 syscall_get_rwlock_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetRWLockInfo");
SceInt32 syscall_get_msgpipe_info(SceUID id, void *info, const InfoSizeBlock *block) __asm__("_sceKernelGetMsgPipeInfo");
// Takes the lightweight condition work area and no size block
SceInt32 syscall_get_lw_cond_info(SceKernelLwCondWork *work, void *info) __asm__("_sceKernelGetLwCondInfo");
// Creates a lightweight condition: {the lightweight mutex work area pointer, the option pointer}
typedef struct CreateLwCondBlock {
    SceKernelLwMutexWork *lw_mutex;
    const void *option;
} CreateLwCondBlock;

// Creates a thread: {size, stack size, attr, cpu affinity mask, option pointer, the caller's address}
typedef struct CreateThreadBlock {
    SceSize size;
    SceSize stack_size;
    SceUInt32 attr;
    SceUInt32 cpu_affinity_mask;
    const void *option;
    const void *caller;
} CreateThreadBlock;

// Creates a condition, the option is only read for its size word
SceUID syscall_create_cond(const char *name, SceUInt32 attr, SceUID mutex, const void *option) __asm__("_sceKernelCreateCond");
SceInt32 syscall_create_lw_cond(SceKernelLwCondWork *work, const char *name, SceUInt32 attr, const CreateLwCondBlock *block) __asm__("_sceKernelCreateLwCond");
SceUID syscall_create_thread(const char *name, SceKernelThreadEntry entry, int priority, const CreateThreadBlock *block) __asm__("sceKernelCreateThreadForUser");
SceInt32 syscall_start_thread(SceUID thread, SceSize args, const void *argp) __asm__("_sceKernelStartThread");

// Semaphore create of the old SDKs: {the maximum count, the option pointer}. Its export has the
// maximum count as a plain argument.
typedef struct CreateSemaBlock {
    SceInt32 max_count;
    const SceKernelSemaOptParam *opt;
} CreateSemaBlock;

SceUID syscall_create_sema_16xx(const char *name, SceUInt32 attr, SceInt32 init_count, const CreateSemaBlock *block) __asm__("_sceKernelCreateSema_16XX");
SceUID create_sema_16xx(const char *name, SceUInt32 attr, SceInt32 init_count, SceInt32 max_count, const SceKernelSemaOptParam *opt) __asm__("sceKernelCreateSema_16XX");

// The system time and system info calls. Both give 0x80020006 for a NULL first argument.
// The info call takes the size word as a pointer to {the size, an unused word}, 8 bytes are read.
typedef struct SystemInfoSizeBlock {
    SceUInt32 size;
    SceUInt32 unused;
} SystemInfoSizeBlock;

SceInt32 syscall_get_system_time(SceUInt64 *time) __asm__("_sceKernelGetSystemTime");
SceInt32 syscall_get_system_info(void *info, const SystemInfoSizeBlock *block) __asm__("_sceKernelGetSystemInfo");

// Waits on several simple events: {the result array pointer, the timeout pointer}
typedef struct WaitMultipleEventsBlock {
    ResultEvent *results;
    SceUInt32 *timeout;
} WaitMultipleEventsBlock;

SceInt32 syscall_wait_multiple_events(const WaitEvent *events, SceUInt32 count, SceUInt32 mode, const WaitMultipleEventsBlock *block) __asm__("_sceKernelWaitMultipleEvents");
SceInt32 syscall_wait_multiple_events_cb(const WaitEvent *events, SceUInt32 count, SceUInt32 mode, const WaitMultipleEventsBlock *block) __asm__("_sceKernelWaitMultipleEventsCB");
// sceIoLseek: {the offset low word, the offset high word, the whence, a word that isn't read}. The
// offset comes again in the third and fourth argument and the result is 64 bit.
typedef struct IoSeekBlock {
    SceUInt32 low;
    SceUInt32 high;
    SceInt32 whence;
    SceUInt32 unused;
} IoSeekBlock;

SceInt32 syscall_io_open(const char *path, SceInt32 flags, SceMode mode, const IoOptBlock *opt) __asm__("_sceIoOpen");
SceInt32 syscall_io_dopen(const char *path, const IoOptBlock *opt) __asm__("_sceIoDopen");
SceInt32 syscall_io_getstat(const char *path, void *stat, const IoOptBlock *opt) __asm__("_sceIoGetstat");
SceInt32 syscall_io_chstat(const char *path, void *stat, SceInt32 bits, const IoOptBlock *opt) __asm__("_sceIoChstat");
SceInt64 syscall_io_lseek(SceUID fd, const IoSeekBlock *block, SceUInt32 low, SceUInt32 high) __asm__("_sceIoLseek");
