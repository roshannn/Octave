#include <cstdlib>
#include <pthread.h>
#include <os/lock.h>

#include <atomic>
namespace {
std::atomic<pthread_t> owner{nullptr};
static_assert(decltype(owner)::is_always_lock_free);
unsigned counts[3]{};
static bool monitoring(){ auto thread=owner.load(std::memory_order_relaxed); return thread && thread==pthread_self(); }
#define HOOK(category, fn, args, call) \
    static auto probe_##fn args -> decltype(fn call) { if(monitoring()) ++counts[category]; return fn call; } \
    __attribute__((used,section("__DATA,__interpose"))) static const struct { decltype(&probe_##fn) replacement; decltype(&fn) original; } entry_##fn = {probe_##fn,fn};
HOOK(0,malloc,(size_t size),(size))
HOOK(0,calloc,(size_t n,size_t size),(n,size))
HOOK(0,realloc,(void* p,size_t size),(p,size))
HOOK(0,posix_memalign,(void** p,size_t alignment,size_t size),(p,alignment,size))
HOOK(0,aligned_alloc,(size_t alignment,size_t size),(alignment,size))
HOOK(1,free,(void* p),(p))
HOOK(2,pthread_mutex_lock,(pthread_mutex_t* m),(m))
HOOK(2,pthread_mutex_trylock,(pthread_mutex_t* m),(m))
HOOK(2,pthread_rwlock_rdlock,(pthread_rwlock_t* m),(m))
HOOK(2,pthread_rwlock_wrlock,(pthread_rwlock_t* m),(m))
HOOK(2,pthread_rwlock_tryrdlock,(pthread_rwlock_t* m),(m))
HOOK(2,pthread_rwlock_trywrlock,(pthread_rwlock_t* m),(m))
HOOK(2,os_unfair_lock_lock,(os_unfair_lock_t m),(m))
HOOK(2,os_unfair_lock_trylock,(os_unfair_lock_t m),(m))
}
extern "C" void probe_begin(){ owner.store(pthread_self(),std::memory_order_relaxed); }
extern "C" void probe_end(){ owner.store(nullptr,std::memory_order_relaxed); }
extern "C" unsigned probe_count(int category){ return counts[category]; }
