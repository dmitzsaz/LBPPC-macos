/* macOS counterparts of the further Win32 calls runtime_lbp3_60fps.c makes (after compat_posix.h): memory queries
 * with Windows' protection values, slim locks, file attributes, and the debugging aids (vectored exception handlers,
 * page guards, other threads' registers), which are not there: those diagnostics report that they could not start,
 * the 60 fps hooks themselves need none of them. */
#ifndef BB_COMPAT_WIN32_MEM_H
#define BB_COMPAT_WIN32_MEM_H
#ifdef __APPLE__
#include "compat_posix.h"
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Protection as Windows gives it (bit values), not compat_posix.h's PROT_* combinations. */
#undef PAGE_NOACCESS
#undef PAGE_EXECUTE_READ
#undef PAGE_EXECUTE_READWRITE
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define PAGE_WRITECOPY 0x08
#define PAGE_EXECUTE 0x10
#define PAGE_EXECUTE_READ 0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_GUARD 0x100
#define MEM_FREE 0x10000
#define MEM_PRIVATE 0x20000
#define MEM_MAPPED 0x40000
#define MEM_IMAGE 0x1000000

static inline int compat_win_to_prot(DWORD protect) {
    switch (protect & 0xff) {
    case PAGE_READONLY: return PROT_READ;
    case PAGE_READWRITE: case PAGE_WRITECOPY: return PROT_READ | PROT_WRITE;
    case PAGE_EXECUTE: return PROT_EXEC;
    case PAGE_EXECUTE_READ: return PROT_READ | PROT_EXEC;
    case PAGE_EXECUTE_READWRITE: return PROT_READ | PROT_WRITE | PROT_EXEC;
    default: return PROT_NONE;
    }
}
static inline DWORD compat_prot_to_win(int prot) {
    const int rwx = prot & (PROT_READ | PROT_WRITE | PROT_EXEC);
    if (rwx == (PROT_READ | PROT_WRITE | PROT_EXEC)) return PAGE_EXECUTE_READWRITE;
    if (rwx == (PROT_READ | PROT_EXEC)) return PAGE_EXECUTE_READ;
    if (rwx == PROT_EXEC) return PAGE_EXECUTE;
    if (rwx & PROT_WRITE) return PAGE_READWRITE;
    if (rwx == PROT_READ) return PAGE_READONLY;
    return PAGE_NOACCESS;
}

typedef struct {
    void *BaseAddress, *AllocationBase;
    DWORD AllocationProtect;
    SIZE_T RegionSize;
    DWORD State, Protect, Type;
} MEMORY_BASIC_INFORMATION;

/* As on Windows: BaseAddress is the page of `address`, RegionSize what is left of the region from there; an address
 * between mappings is MEM_FREE up to the next one. */
static inline SIZE_T VirtualQuery(const void *address, MEMORY_BASIC_INFORMATION *info, SIZE_T size) {
    if (!info || size < sizeof(*info)) return 0;
    const uintptr_t page_size = (uintptr_t)getpagesize();
    const uintptr_t page = (uintptr_t)address & ~(page_size - 1);
    mach_vm_address_t start = page;
    mach_vm_size_t length = 0;
    vm_region_basic_info_data_64_t basic;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object = MACH_PORT_NULL;
    memset(info, 0, sizeof(*info));
    info->BaseAddress = (void *)page;
    const kern_return_t kr = mach_vm_region(mach_task_self(), &start, &length, VM_REGION_BASIC_INFO_64,
                                            (vm_region_info_t)&basic, &count, &object);
    if (kr != KERN_SUCCESS || start > page) {
        info->State = MEM_FREE;
        info->Protect = PAGE_NOACCESS;
        info->RegionSize = kr == KERN_SUCCESS ? (SIZE_T)(start - page) : page_size;
        return sizeof(*info);
    }
    info->AllocationBase = (void *)(uintptr_t)start;
    info->RegionSize = (SIZE_T)(start + length - page);
    info->State = MEM_COMMIT;
    info->Protect = compat_prot_to_win(basic.protection);
    info->AllocationProtect = compat_prot_to_win(basic.max_protection);
    info->Type = basic.shared ? MEM_MAPPED : MEM_PRIVATE;
    return sizeof(*info);
}

/* Whole pages; the old protection is the first page's. PAGE_GUARD is not available (FALSE). */
static inline BOOL compat_virtual_protect(void *address, size_t size, DWORD protect, DWORD *old) {
    if (protect & PAGE_GUARD) return FALSE;
    MEMORY_BASIC_INFORMATION was;
    if (old) *old = VirtualQuery(address, &was, sizeof(was)) && was.State == MEM_COMMIT ? was.Protect : PAGE_NOACCESS;
    const uintptr_t page = (uintptr_t)getpagesize();
    const uintptr_t from = (uintptr_t)address & ~(page - 1);
    const uintptr_t to = ((uintptr_t)address + size + page - 1) & ~(page - 1);
    return mprotect((void *)from, to - from, compat_win_to_prot(protect)) == 0;
}
#undef VirtualProtect
#define VirtualProtect compat_virtual_protect

/* Slim reader/writer locks, taken exclusively only. */
typedef pthread_mutex_t SRWLOCK;
#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
static inline void AcquireSRWLockExclusive(SRWLOCK *lock) { pthread_mutex_lock(lock); }
static inline void ReleaseSRWLockExclusive(SRWLOCK *lock) { pthread_mutex_unlock(lock); }
static inline long _InterlockedExchange(volatile long *target, long value) {
    return __atomic_exchange_n(target, value, __ATOMIC_SEQ_CST);
}

/* Files and the environment. */
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
static inline DWORD GetFileAttributesA(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
static inline BOOL DeleteFileA(const char *path) { return unlink(path) == 0; }
static inline int _putenv_s(const char *name, const char *value) { return setenv(name, value, 1); }
typedef void *HMODULE;
static inline HMODULE GetModuleHandleA(const char *name) { (void)name; return NULL; }
static inline DWORD GetModuleFileNameA(HMODULE module, char *name, DWORD size) {
    (void)module;
    if (size) name[0] = 0;
    return 0;
}

/* Debugging aids that are not there: no handler is installed, no other thread is stopped or read. */
#define CALLBACK
#define EXCEPTION_CONTINUE_EXECUTION (-1)
#define EXCEPTION_CONTINUE_SEARCH 0
#define STATUS_GUARD_PAGE_VIOLATION 0x80000001u
#define STATUS_SINGLE_STEP 0x80000004u
#define EXCEPTION_SINGLE_STEP STATUS_SINGLE_STEP
#define CONTEXT_CONTROL 0x1
#define CONTEXT_INTEGER 0x2
#define CONTEXT_DEBUG_REGISTERS 0x10
#define THREAD_SUSPEND_RESUME 0x2
#define THREAD_GET_CONTEXT 0x8
#define THREAD_SET_CONTEXT 0x10
typedef struct {
    DWORD ContextFlags;
    DWORD EFlags;
    DWORD64 Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;
    DWORD64 Rax, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi, R8, R9, R10, R11, R12, R13, R14, R15, Rip;
} CONTEXT;
typedef struct {
    DWORD ExceptionCode;
    ULONGLONG ExceptionInformation[15];
} EXCEPTION_RECORD;
typedef struct {
    EXCEPTION_RECORD *ExceptionRecord;
    CONTEXT *ContextRecord;
} EXCEPTION_POINTERS;
typedef LONG (*PVECTORED_EXCEPTION_HANDLER)(EXCEPTION_POINTERS *);
static inline void *AddVectoredExceptionHandler(unsigned long first, PVECTORED_EXCEPTION_HANDLER handler) {
    (void)first; (void)handler;
    return NULL;
}
static inline HANDLE OpenThread(DWORD access, BOOL inherit, DWORD id) { (void)access; (void)inherit; (void)id; return NULL; }
static inline DWORD SuspendThread(HANDLE thread) { (void)thread; return (DWORD)-1; }
static inline DWORD ResumeThread(HANDLE thread) { (void)thread; return (DWORD)-1; }
static inline BOOL GetThreadContext(HANDLE thread, CONTEXT *context) { (void)thread; (void)context; return FALSE; }
static inline BOOL SetThreadContext(HANDLE thread, const CONTEXT *context) { (void)thread; (void)context; return FALSE; }

#endif
#endif
