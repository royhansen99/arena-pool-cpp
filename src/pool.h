/*
 * Package: arena_pool_cpp
 * Version: 0.4.9
 * License: MIT
 * Github: https://github.com/royhansen99/arena-pool-cpp 
 * Author: Roy Hansen (https://github.com/royhansen99)
 * Description: A very fast memory allocator library with an arena/bump-allocator,
 *              a pool-allocator, a hashmap-allocator,  and a vector-like
 *              array-allocator. Also includes a string implementation.
 *              Single header c++11 library.
 */
#pragma once

#include <cstdlib>
#include <cstddef>
#include <type_traits>
#include <functional>
#include <new>

namespace apc {

template <typename T>
struct pool_item {
  pool_item* next; 
  pool_item* prev; 
  T value;
};

template <typename T, typename Compare>
static pool_item<T>* __pool_merge_sort_merge(pool_item<T>* a, pool_item<T>* b, Compare& cmp) {
  pool_item<T>* head = nullptr;
  pool_item<T>* prev = nullptr;
  pool_item<T>** tail = &head;

  while (a && b) {
    pool_item<T>* picked;

    if (cmp(b->value, a->value)) {
      picked = a;
      a = a->next;
    } else {
      picked = b;
      b = b->next;
    }

    picked->prev = prev;
    prev = picked;

    *tail = picked;
    tail = &picked->next;
  }

  pool_item<T>* rem = a ? a : b;
  *tail = rem;

  if (rem) rem->prev = prev;

  return head;
}

template <typename T, typename Compare>
static pool_item<T>* __pool_merge_sort(pool_item<T>* head, Compare& cmp) {
  if (!head || !head->next) return head;

  pool_item<T>* slow = head;
  pool_item<T>* fast = head->next;

  while (fast && fast->next) {
    slow = slow->next;
    fast = fast->next->next;
  }

  pool_item<T>* mid = slow->next;
  slow->next = nullptr;

  pool_item<T>* left = __pool_merge_sort(head, cmp);
  pool_item<T>* right = __pool_merge_sort(mid, cmp);

  return __pool_merge_sort_merge(left, right, cmp);
}

template <typename T>
struct pool_page {
  pool_item<T>* buffer;
  size_t size;
};

template <typename T, size_t S>
struct pool_page_fixed {
  pool_item<T> buffer[S];
  size_t size = S;
};

template <typename T, size_t S, bool FORCE_TRIVIAL_COPY = false>
class pool_fixed;

#define POOL_CLASS_COMMON(A) \
  private: \
    pool_item<T>* free_ptr = nullptr; \
    pool_item<T>* use_ptr = nullptr; \
    pool_item<T>* last_ptr = nullptr; \
    size_t _used = 0; \
    \
  public: \
    class iterator { \
      pool_item<T>* it; \
      bool _reverse; \
    public: \
      explicit iterator(pool_item<T>* begin, bool reverse = false): \
        it(begin), _reverse(reverse) { } \
      \
      T& operator*() const { return it->value; } \
      \
      bool operator!=(const iterator& other) const { return it != other.it; } \
      \
      bool operator!=(const void* other) const { return it != other; } \
      \
      iterator& operator+(size_t count) { \
        while(count > 0 && it) { \
          count--; \
          operator++(); \
        } \
        \
        return *this; \
      } \
      \
      iterator& operator++() { \
        if(!it) return *this; \
        \
        it = _reverse ? (*it).next : (*it).prev; \
        \
        return *this; \
      } \
    }; \
    \
    iterator begin() const { \
      return iterator(last_ptr); \
    } \
    \
    iterator rbegin() const { \
      return iterator(use_ptr, true); \
    } \
    \
    const iterator end() const { \
      return iterator(nullptr); \
    } \
    \
    const iterator rend() const { \
      return iterator(nullptr); \
    } \
    A& operator=(pool<T, FORCE_TRIVIAL_COPY>& other) { \
      if(_used) reset(); \
      \
      for(auto &i : other) { \
        if(!allocate(i)) \
          break; \
      } \
      return *this; \
    } \
    \
    template <size_t Z> \
    A& operator=(pool_fixed<T, Z, FORCE_TRIVIAL_COPY>& other) { \
      if(_used) reset(); \
      \
      for(auto &i : other) { \
        if(!allocate(i)) \
          break; \
      } \
      \
      return *this; \
    } \
    \
    size_t size() const { \
      size_t total_size = 0; \
      \
      for(size_t i = 0; i < pages_size; i++) { \
        total_size += pages[i].size; \
      } \
      \
      return total_size; \
    } \
    \
    size_t used() const { \
      return _used; \
    } \
    \
    void reset() { \
      if(!pages_size) return; \
      \
      if(!std::is_trivially_destructible<T>::value && !FORCE_TRIVIAL_COPY) { \
        while(use_ptr) { \
          use_ptr->value.~T(); \
          use_ptr = use_ptr->next; \
        } \
      } \
      \
      pool_item<T>* previous = nullptr; \
      for(size_t i = 0; i < pages_size; i++) { \
        for(size_t z = 0; z < pages[i].size; z++) { \
          if(previous != nullptr) previous->next = &(pages[i].buffer[z]); \
          \
          previous = &(pages[i].buffer[z]); \
          previous->prev = nullptr; \
          previous->next = nullptr; \
        } \
      } \
      \
      previous->next = nullptr; \
      free_ptr = &(pages[0].buffer[0]); \
      \
      _used = 0; \
      last_ptr = nullptr; \
      use_ptr = nullptr; \
    } \
    \
    template <typename... Args> \
    T* allocate_new(Args&&... args) { \
      T* new_item = allocate_raw(); \
      \
      if(!new_item) return nullptr; \
      \
      return new (new_item) T(std::forward<Args>(args)...); \
    } \
    \
    template <typename U> \
    T* allocate(U& item) { \
      T* new_item = allocate_raw(); \
      \
      if(!new_item) return nullptr; \
      \
      if(std::is_trivially_copyable<T>::value || FORCE_TRIVIAL_COPY) \
        memcpy(new_item, &item, sizeof(T)); \
      else \
        new (new_item) T(std::forward<U>(item)); \
      \
      return new_item; \
    } \
    \
    template <typename U> \
    T* allocate(U&& item) { \
      return allocate(item); \
    } \
    \
    void deallocate(T* ptr) { \
      if(ptr == nullptr) return; \
      \
      /* Use offsetof to safely get the address of the containing PoolItem. */ \
      /* We subtract the offset of the 'value' member from the 'ptr'. */ \
      pool_item<T>* item = reinterpret_cast<pool_item<T>*>( \
        reinterpret_cast<char*>(ptr) - offsetof(pool_item<T>, value) \
      ); \
      \
      /* ptr->prev is only set if allocated, otherwise if an item is free */ \
      /* it is nullptr. */ \
      if(use_ptr != item && item->prev == nullptr) return; \
      \
      if(!std::is_trivially_destructible<T>::value && !FORCE_TRIVIAL_COPY) item->value.~T(); \
      \
      if(last_ptr == item) last_ptr = item->prev; \
      if(item->prev) item->prev->next = item->next; \
      if(item->next) item->next->prev = item->prev; \
      if(use_ptr == item) use_ptr = item->next; \
      \
      item->next = free_ptr; \
      item->prev = nullptr; \
      free_ptr = item; \
      \
      _used--; \
    } \
    pool_item<T>* used_ptr() { \
      return use_ptr; \
    } \
    \
    template <typename COMPARE = std::less<T>> \
    void sort(COMPARE cmp = COMPARE()) { \
      if(!use_ptr) return; \
      \
      use_ptr = __pool_merge_sort(use_ptr, cmp); \
      \
      if(use_ptr) use_ptr->prev = nullptr; \
      \
      for(auto* i = use_ptr; i != nullptr; i = i->next) \
        if(i->next == nullptr) last_ptr = i; \
    } \
    \
    void rsort() { \
      sort(std::greater<T>()); \
    }

template <typename T, bool FORCE_TRIVIAL_COPY = false>
class pool {
private:
  #ifdef APC_ARENA
  apc::arena* arena = nullptr;
  #endif

  pool_page<T>* pages = nullptr;
  size_t pages_size = 0;

  void destroy() {
    #ifdef APC_ARENA
    arena = nullptr;
    #endif

    pages = nullptr;
    pages_size = 0;

    free_ptr = nullptr;
    use_ptr = nullptr;
    last_ptr = nullptr;
    _used = 0;
  }

  void free_resources() {
    if(!std::is_trivially_destructible<T>::value && !FORCE_TRIVIAL_COPY) {
      while(use_ptr) {
        use_ptr->value.~T();
        use_ptr = use_ptr->next;
      }
    }

    #ifdef APC_ARENA
    if(!arena) {
    #endif
      for(size_t i = 0; i < pages_size; i++) {
        free(pages[i].buffer);
      }

      free(pages);
    #ifdef APC_ARENA
    }
    #endif

    destroy();
  }

public:
  T* allocate_raw() {
    if(!free_ptr) {
      if(!grow(size() ? size() : 1)) return nullptr;
    }

    pool_item<T>* chunk = free_ptr;
    free_ptr = free_ptr->next;

    if(use_ptr) use_ptr->prev = chunk;

    if(!last_ptr) last_ptr = chunk;

    chunk->next = use_ptr;
    chunk->prev = nullptr;
    use_ptr = chunk;
    _used++;

    return &chunk->value;
  }

  POOL_CLASS_COMMON(pool)

public:
  #ifdef APC_ARENA
  pool(apc::arena& _arena, const size_t pool_size = 0) : arena(&_arena) {
    if(pool_size) grow(pool_size);
  }
  #endif

  pool(const size_t pool_size = 0) {
    if(pool_size) grow(pool_size);
  }

  pool(pool<T>&& other) {
    pages = other.pages;
    pages_size = other.pages_size;

    free_ptr = other.free_ptr;
    use_ptr = other.use_ptr;
    last_ptr = other.last_ptr;
    _used = other._used;

    other.destroy();
  }

  ~pool() {
    free_resources();
  }

  pool& operator=(pool&& other) {
    free_resources();

    pages = other.pages;
    pages_size = other.pages_size;

    free_ptr = other.free_ptr;
    use_ptr = other.use_ptr;
    last_ptr = other.last_ptr;
    _used = other._used;

    other.destroy();

    return *this;
  }

  void init(const size_t pool_size) {
    if(pool_size) grow(pool_size);
  }

  #ifdef APC_ARENA
  void init(apc::arena& _arena, const size_t pool_size) {
    if(size() == 0) arena = &_arena;

    if(pool_size) grow(pool_size);
  }
  #endif

  bool grow(const size_t size) {
    pool_item<T>* new_buffer = nullptr;
    size_t new_count = pages_size + 1;

    #ifdef APC_ARENA
    if(arena)
      new_buffer = arena->allocate_size<pool_item<T>>(size);
    else
    #endif
      new_buffer = static_cast<pool_item<T>*>(malloc(sizeof(pool_item<T>) * size));

    if(!new_buffer) return false;

    pool_page<T>* new_list = nullptr;

    #ifdef APC_ARENA
    if(arena)
      new_list = arena->allocate_size<pool_page<T>>(new_count);
    else if(pages_size)
      new_list = static_cast<pool_page<T>*>(realloc(pages, sizeof(pool_page<T>) * new_count));
    else
      new_list = static_cast<pool_page<T>*>(malloc(sizeof(pool_page<T>) * new_count));
    #else
    if(pages_size)
      new_list = static_cast<pool_page<T>*>(realloc(pages, sizeof(pool_page<T>) * new_count));
    else
      new_list = static_cast<pool_page<T>*>(malloc(sizeof(pool_page<T>) * new_count));
    #endif

    if(!new_list) {
      #ifdef APC_ARENA
      if(!arena)
      #endif
        free(new_buffer);

      return false;
    }

    #ifdef APC_ARENA
    if(arena && pages_size)
      memcpy(new_list, pages, sizeof(pool_page<T>) * pages_size);
    #endif

    new_list[new_count - 1] = { new_buffer, size };
    pages = new_list;
    pages_size = new_count;

    for(size_t i = 1; i < size; i++) {
      new_buffer[i - 1].next = &(new_buffer[i]);
    }
    
    new_buffer[size - 1].next = free_ptr;
    free_ptr = &(new_buffer[0]);

    return true;
  }
};

template <typename T, size_t S, bool FORCE_TRIVIAL_COPY>
class pool_fixed {
private:
  pool_page_fixed<T, S> pages[1];  
  size_t pages_size = 1;

public:
  T* allocate_raw() {
    if(!free_ptr) return nullptr;

    pool_item<T>* chunk = free_ptr;
    free_ptr = free_ptr->next;

    if(use_ptr) use_ptr->prev = chunk;

    if(!last_ptr) last_ptr = chunk;

    chunk->next = use_ptr;
    chunk->prev = nullptr;
    use_ptr = chunk;
    _used++;

    return &chunk->value;
  }

  POOL_CLASS_COMMON(pool_fixed)

public:
  pool_fixed() {
    reset();
  }

  ~pool_fixed() {
    if(!std::is_trivially_destructible<T>::value && !FORCE_TRIVIAL_COPY) {
      while(use_ptr != nullptr) {
        use_ptr->value.~T();
        use_ptr = use_ptr->next;
      }
    }
  }
};

}
