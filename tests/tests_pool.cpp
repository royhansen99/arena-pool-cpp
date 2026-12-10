// COMPILE: clang++ -std=c++11 -Wall -g -fsanitize=address tests/tests_pool.cpp

#include <cassert>
#include <cstring>
#include <iostream>
#include <string>
#include "../src/arena.h"
#include "../src/pool.h"

int main() {
  std::cout << "Running apc::pool tests...\n";

  // ------------------------------------------------------------------
  // Basic allocation bounds
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool(3);
    assert(pool.size() == 3);
    assert(pool.used() == 0);

    int* a = pool.allocate_new(111);
    int* b = pool.allocate_new(222);
    int* c = pool.allocate_new(333);
    assert(a && b && c);
    assert(*a == 111 && *b == 222 && *c == 333);
    assert(pool.used() == 3 && pool.size() == 3);
  }

  // ------------------------------------------------------------------
  // Deallocation + reuse (no overflow)
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool(2);
    int* p1 = pool.allocate_new(1);
    int* p2 = pool.allocate_new(2);
    pool.deallocate(p1);
    pool.deallocate(p2);

    int* p3 = pool.allocate_new(3);
    int* p4 = pool.allocate_new(4);
    assert(p3 && p4);  // reuse works
  }

  // ------------------------------------------------------------------
  // grow() and reset() correctness + no corruption
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool(1);
    int* p = pool.allocate_new(42);
    assert(p);

    assert(pool.grow(2));  // grow by 2
    assert(pool.size() == 3);

    int* q = pool.allocate_new(99);
    int* r = pool.allocate_new(100);
    assert(q && r);
    assert(pool.used() == 3);

    pool.deallocate(q);
    pool.deallocate(r);
    pool.deallocate(p);
    assert(pool.used() == 0);  // all back in free list

    pool.allocate_new(444);
    pool.allocate_new(333);
    assert(pool.used() == 2);

    pool.reset();
    assert(pool.used() == 0);
    assert(
      pool.allocate_new(9) && // ok
      pool.allocate_new(6) && // ok
      pool.allocate_new(4) // ok
    );
  }

  // ------------------------------------------------------------------
  // Arena backend + grow
  // ------------------------------------------------------------------
  {
    apc::arena arena(1024 * 10);
    apc::pool<int> pool(arena, 2);
    assert(pool.size() == 2);

    int* a = pool.allocate_new(1);
    int* b = pool.allocate_new(2);
    assert(a && b);

    assert(pool.grow(3));
    assert(pool.size() == 5);

    assert(pool.allocate_new(3));
  }

  // ------------------------------------------------------------------
  // nullptr safety
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool(1);
    pool.deallocate(nullptr);  // must not crash
    int* p = pool.allocate_new(3);
    pool.deallocate(p);
    assert(p);
    pool.deallocate(p);
    pool.deallocate(nullptr);
  }

  // ------------------------------------------------------------------
  // 100K alloc/dealloc/grow/reset cycles
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool(1000);
    int* ptrs[1000] = {nullptr};

    for (int cycle = 0; cycle < 100; ++cycle) {
        // Fill half
        for (int i = 0; i < 500; ++i)
            ptrs[i] = pool.allocate_new(i);

        // Grow mid-cycle
        if (cycle == 30 || cycle == 60)
            assert(pool.grow(500));

        // Deallocate in reverse
        for (int i = 499; i >= 0; --i)
            if (ptrs[i]) pool.deallocate(ptrs[i]), ptrs[i] = nullptr;

        // Full reset every 25 cycles
        if (cycle % 25 == 0) {
            pool.reset();
            assert(pool.used() == 0);
        }
    }

    assert(pool.used() == 0);
  }

  // ------------------------------------------------------------------
  // Using with a class 
  // ------------------------------------------------------------------
  {
    class Person {
    public:
      std::string name; 
      int age;

      Person(const char* n, int&& a) {
        name = n; 
        age = a;
      }
    };

    apc::pool<Person> pool(3);

    Person* john = pool.allocate_new("John", 20);
    Person* jane = pool.allocate_new("Jane", 22);

    assert(
      pool.size() == 3 &&
      pool.used() == 2 &&
      john->name == "John" && john->age == 20 &&
      jane->name == "Jane" && jane->age == 22
    );

    pool.deallocate(john);

    assert(
      pool.used() == 1 
    );

    Person* jack = pool.allocate_new("Jack", 40);

    // The address of "John" was freed and was therefore
    // used for the new "Jack" item, assert that values
    // are set to Jack.
    assert(
      john->name == "Jack" &&
      john->age == 40 &&
      john == jack 
    );
  }

  // ------------------------------------------------------------------
  // Using with a struct 
  // ------------------------------------------------------------------
  {
    struct Person {
      std::string name;
      int age;
    };

    apc::pool<Person> pool(2);

    auto* john = pool.allocate(Person{"John", 20});

    assert(
      john->name == "John" &&
      john->age == 20
    );
  }

  // ------------------------------------------------------------------
  // Grow automatically
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool;

    pool.allocate(1);
    pool.allocate(2);
    pool.allocate(3);

    assert(
      pool.size() == 4 &&
      pool.used() == 3 
    );

    pool.allocate(4);
    pool.allocate(5);

    assert(
      pool.size() == 8 &&
      pool.used() == 5 
    );
  }

  // ------------------------------------------------------------------
  // Iterator 
  // ------------------------------------------------------------------
  {
    apc::pool<int> pool;

    for(auto& i : {1,2,3,4}) pool.allocate(i);

    char num[3] = {'\0'};

    {
      std::string result;

      for(auto& i : pool) {
        snprintf(num, 3, "%d", i);

        if(result != "") result += ",";

        result += num;
      }

      assert(result == "1,2,3,4" && *(pool.begin() + 1) == 2 &&
        *(pool.rbegin() + 1) == 3);
    }

    {
      std::string result;

      for(auto it = pool.rbegin(); it != pool.rend(); ++it) {
        snprintf(num, 3, "%d", *it);

        if(result != "") result += ",";

        result += num;
      }

      assert(result == "4,3,2,1");
    }

    {
      // Remove last item (4).
      pool.deallocate(&*pool.rbegin());

      std::string result;

      for(auto it = pool.rbegin(); it != pool.rend(); ++it) {
        snprintf(num, 3, "%d", *it);

        if(result != "") result += ",";

        result += num;
      }

      assert(result == "3,2,1");
    }
  }

  // ------------------------------------------------------------------
  // Static pool 
  // ------------------------------------------------------------------
  {
    apc::pool_fixed<int, 3> pool;
    assert(pool.size() == 3 && pool.used() == 0);

    int* a = pool.allocate_new(111);
    int* b = pool.allocate_new(222);
    int* c = pool.allocate_new(333);
    int* d = pool.allocate_new(444);

    assert(
      a != nullptr && b != nullptr && c != nullptr && d == nullptr &&
      *a == 111 && *b == 222 && *c == 333 &&
      pool.used() == 3 && pool.size() == 3
    );

    pool.deallocate(b);

    assert(pool.used() == 2);
  }


  // ------------------------------------------------------------------
  // Move semantics 
  // ------------------------------------------------------------------
  {
    apc::pool<int> first;

    first.allocate(1);
    first.allocate(2);
    first.allocate(3);
    auto* last = first.allocate(4);

    apc::pool<int> second(std::move(first));

    assert(first.used() == 0 && second.used() == 4 &&
      &*second.rbegin() == last && *last == 4);

    apc::pool<int> third;
    third = std::move(second);

    assert(second.used() == 0 && third.used() == 4 &&
      &*third.rbegin() == last && *last == 4);
  }

  // ------------------------------------------------------------------
  // Copy semantics 
  // ------------------------------------------------------------------
  {
    apc::pool<int> first;

    for(auto& i : {1,2,3})
      first.allocate(i);

    apc::pool<int> second;
    second = first;

    assert(second.used() == 3 && *second.begin() == 1 &&
      *second.rbegin() == 3);

    apc::pool_fixed<int, 5> third;
    third = second;

    assert(third.used() == 3 && *third.begin() == 1 &&
      *third.rbegin() == 3);

    first.reset();
    first = third;

    assert(first.used() == 3 && *first.begin() == 1 &&
      *first.rbegin() == 3);
  }

  // ------------------------------------------------------------------
  // Sorting 
  // ------------------------------------------------------------------
  {
    apc::pool<int> list;
    std::string result;
    
    for(auto& i : {8,5,1,9,4,7,0,3,2,6}) list.allocate_new(i);

    {
      list.sort();

      for(auto&i : list) result += std::to_string(i);

      assert(result == "0123456789");

      result = "";
      for(auto it = list.rbegin(); it != list.rend(); ++it) result += std::to_string(*it);

      assert(result == "9876543210");
    }

    {
      list.rsort();

      result = "";
      for(auto&i : list) result += std::to_string(i);

      assert(result == "9876543210");

      result = "";
      for(auto it = list.rbegin(); it != list.rend(); ++it) result += std::to_string(*it);

      assert(result == "0123456789");
    }
  }
}
