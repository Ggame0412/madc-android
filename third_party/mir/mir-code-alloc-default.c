/* This file is a part of MIR project.
   Copyright (C) 2018-2024 Vladimir Makarov <vmakarov.gcc@gmail.com>.
*/

#include <stdlib.h>
#include "mir-code-alloc.h"

#ifdef __GNUC__
#define CODE_ALLOC_UNUSED __attribute__ ((unused))
#else
#define CODE_ALLOC_UNUSED
#endif

#ifndef _WIN32
#include <sys/mman.h>
#include <unistd.h>

#if defined(MIR_DUAL_MAPPING) && (defined(__linux__) || defined(__ANDROID__))
#include <fcntl.h>
#include <sys/syscall.h>
#include <linux/memfd.h>
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif
#if !defined(SYS_memfd_create) && defined(__NR_memfd_create)
#define SYS_memfd_create __NR_memfd_create
#endif
#endif

static inline int get_native_mem_protect_flags (MIR_mem_protect_t prot) {
  return prot == PROT_WRITE_EXEC ?
#if defined(__riscv)
    (PROT_WRITE | PROT_READ | PROT_EXEC)
#else
    (PROT_WRITE | PROT_EXEC)
#endif
    : (PROT_READ | PROT_EXEC);
}

#if defined(__APPLE__) && defined(__aarch64__)
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#endif

#if !defined(MIR_BOOTSTRAP) || !defined(__APPLE__) || !defined(__aarch64__)
int default_mem_protect (void *addr, size_t len, MIR_mem_protect_t prot,
                         void *user_data CODE_ALLOC_UNUSED) {
  int native_prot = get_native_mem_protect_flags (prot);
#if !defined(__APPLE__) || !defined(__aarch64__)
  return mprotect (addr, len, native_prot);
#else
  if ((native_prot & PROT_WRITE) && pthread_jit_write_protect_supported_np ())
    pthread_jit_write_protect_np (FALSE);
  if (native_prot & PROT_READ) {
    if (pthread_jit_write_protect_supported_np ()) pthread_jit_write_protect_np (TRUE);
    sys_icache_invalidate (addr, len);
  } else if (0) {
    if (mprotect (addr, len, native_prot) != 0) {
      perror ("mem_protect");
      fprintf (stderr, "good bye!\n");
      exit (1);
    }
  }
  return 0;
#endif
}

#else /* MIR_BOOTSTRAP && __APPLE__ && __aarch64__ */
/* In bootstrap mode on Apple Silicon these are provided by the native binary.  Declaration is needed so the
   struct initializer and import_resolver can reference it — the MIR linker resolves it via import_resolver.  */
int default_mem_protect (void *addr, size_t len, MIR_mem_protect_t prot, void *user_data);
#endif

static int default_mem_unmap (void *addr, size_t len, void *user_data CODE_ALLOC_UNUSED) {
  return munmap (addr, len);
}

static void *default_mem_map (size_t len, void *user_data CODE_ALLOC_UNUSED) {
#if defined(__APPLE__) && defined(__aarch64__)
  return mmap (NULL, len, PROT_EXEC | PROT_WRITE | PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_JIT,
               -1, 0);
#else
  return mmap (NULL, len, PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
}

#if defined(MIR_DUAL_MAPPING) && (defined(__linux__) || defined(__ANDROID__)) \
    && defined(SYS_memfd_create)
#define MIR_HAS_DEFAULT_DUAL_MAPPING 1
static int default_mem_map_dual (size_t len, void **rx_addr, void **rw_addr,
                                 void *user_data CODE_ALLOC_UNUSED) {
  int fd;
  void *rw, *rx;

  *rx_addr = *rw_addr = NULL;
  fd = (int) syscall (SYS_memfd_create, "mir-jit", MFD_CLOEXEC);
  if (fd < 0) return -1;
  if (ftruncate (fd, (off_t) len) != 0) {
    close (fd);
    return -1;
  }
  rw = mmap (NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (rw == MAP_FAILED) {
    close (fd);
    return -1;
  }
  rx = mmap (NULL, len, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
  if (rx == MAP_FAILED) {
    munmap (rw, len);
    close (fd);
    return -1;
  }
  close (fd);
  *rx_addr = rx;
  *rw_addr = rw;
  return 0;
}

static int default_mem_unmap_dual (void *rx_addr, void *rw_addr, size_t len,
                                   void *user_data CODE_ALLOC_UNUSED) {
  int rx_res = munmap (rx_addr, len);
  int rw_res = munmap (rw_addr, len);
  return rx_res == 0 && rw_res == 0 ? 0 : -1;
}
#endif

#else /* _WIN32 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static int default_mem_protect (void *addr, size_t len, MIR_mem_protect_t prot, void *user_data CODE_ALLOC_UNUSED) {
  int native_prod = prot == PROT_WRITE_EXEC ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
  DWORD old_prot = 0;
  return VirtualProtect (addr, len, native_prod, &old_prot) ? 0 : -1;
}

static int default_mem_unmap (void *addr, size_t len, void *user_data CODE_ALLOC_UNUSED) {
  return VirtualFree (addr, len, MEM_RELEASE) ? 0 : -1;
}

static void *default_mem_map (size_t len, void *user_data CODE_ALLOC_UNUSED) {
  return VirtualAlloc (NULL, len, MEM_COMMIT, PAGE_EXECUTE);
}
#endif /* _WIN32 */

static struct MIR_code_alloc default_code_alloc = {
  .mem_map = default_mem_map,
  .mem_unmap = default_mem_unmap,
  .mem_protect = default_mem_protect,
  .user_data = NULL
};
