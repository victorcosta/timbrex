#pragma once

// Contador de alocações (TBX-203). Substitui o new/delete globais do executável: inclua em um único .cpp por
// executável de teste. Fica ligado só na thread de áudio (simulada), durante o process().
#include <atomic>
#include <cstdlib>
#include <new>
#if defined (_WIN32)
 #include <malloc.h>   // _aligned_malloc / _aligned_free
#endif

namespace AllocCounter
{
    inline thread_local bool active = false;
    inline std::atomic<int> allocs { 0 }, frees { 0 };

    inline void* allocate (std::size_t n)
    {
        if (active) ++allocs;
        return std::malloc (n == 0 ? 1 : n);
    }

    inline void release (void* p) noexcept
    {
        if (p != nullptr && active) ++frees;
        std::free (p);
    }

    // new/delete alinhados: no MSVC não há posix_memalign, e o que _aligned_malloc devolve só sai com _aligned_free.
    inline void* allocateAligned (std::size_t n, std::size_t align)
    {
        if (active) ++allocs;
        if (align < sizeof (void*)) align = sizeof (void*);
       #if defined (_WIN32)
        return _aligned_malloc (n == 0 ? 1 : n, align);
       #else
        void* p = nullptr;
        return posix_memalign (&p, align, n == 0 ? 1 : n) == 0 ? p : nullptr;
       #endif
    }

    inline void releaseAligned (void* p) noexcept
    {
        if (p != nullptr && active) ++frees;
       #if defined (_WIN32)
        _aligned_free (p);
       #else
        std::free (p);
       #endif
    }
}

void* operator new (std::size_t n)                                     { if (auto* p = AllocCounter::allocate (n)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t n)                                   { if (auto* p = AllocCounter::allocate (n)) return p; throw std::bad_alloc(); }
void* operator new (std::size_t n, std::align_val_t a)                 { if (auto* p = AllocCounter::allocateAligned (n, (std::size_t) a)) return p; throw std::bad_alloc(); }
void* operator new[] (std::size_t n, std::align_val_t a)               { if (auto* p = AllocCounter::allocateAligned (n, (std::size_t) a)) return p; throw std::bad_alloc(); }
void* operator new (std::size_t n, const std::nothrow_t&) noexcept     { return AllocCounter::allocate (n); }
void* operator new[] (std::size_t n, const std::nothrow_t&) noexcept   { return AllocCounter::allocate (n); }
void operator delete (void* p) noexcept                                { AllocCounter::release (p); }
void operator delete[] (void* p) noexcept                              { AllocCounter::release (p); }
void operator delete (void* p, std::size_t) noexcept                   { AllocCounter::release (p); }
void operator delete[] (void* p, std::size_t) noexcept                 { AllocCounter::release (p); }
void operator delete (void* p, std::align_val_t) noexcept              { AllocCounter::releaseAligned (p); }
void operator delete[] (void* p, std::align_val_t) noexcept            { AllocCounter::releaseAligned (p); }
void operator delete (void* p, std::size_t, std::align_val_t) noexcept { AllocCounter::releaseAligned (p); }
void operator delete[] (void* p, std::size_t, std::align_val_t) noexcept { AllocCounter::releaseAligned (p); }
