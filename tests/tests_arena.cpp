// COMPILE: clang++ -std=c++11 -Wall -g -fsanitize=address tests_arena.cpp

#include "../src/arena.h"
#include "../src/string.h"
#include <cassert>
#include <cstring>
#include <iostream>

int main() {
  std::cout << "Running apc::arena tests...\n";

  // ------------------------------------------------------------------
  // Basic allocation bounds
  // ------------------------------------------------------------------
  {
    {
      size_t three_ints = sizeof(int) * 3;
      apc::arena arena(three_ints);

      assert(
        arena.size() == three_ints &&
        arena.used() == 0
      );

      int* a = arena.allocate_new<int>(111);
      int* b = arena.allocate_new<int>(222);
      int* c = arena.allocate_new<int>(333);

      assert(a && b && c);
      assert(*a == 111 && *b == 222 && *c == 333);
      assert(arena.used() == three_ints);

      arena.resize(500); // Resize and clear arena.
      assert(arena.size() == 500 && arena.used() == 0);

      char* name = arena.allocate_size<char>(20);
      strncpy(name, "John Doe", 20);

      char* country = arena.allocate_size<char>(20);
      strncpy(country, "England", 20);

      assert(
        strcmp(country, "England") == 0 &&
        strcmp(name, "John Doe") == 0 &&
        arena.used() == sizeof(char) * 40
      );
    }

    {
      apc::arena arena(1000);
      std::string* a = arena.allocate_new<std::string>("Hello world!");
      std::string* b = arena.allocate_new<std::string>(std::string("Test"));
      std::string item("Test");
      std::string* c = arena.allocate_new<std::string>(item);
      item = "Changed";

      assert(
        *a == "Hello world!" &&
        *b == "Test" &&
        *c == "Test" &&
        item == "Changed"
      );
    }

    {
      apc::arena arena(1000);

      std::string* a = arena.allocate<std::string>(
        std::string("Hello")
      );

      std::string* b = arena.allocate<std::string>(
        "Hello"
      );

      int* c = arena.allocate<int>(9);

      assert(
        *a == "Hello" &&
        *b == "Hello" &&
        *c == 9
      );
    }

    {
      apc::arena arena(1000);

      char text[] = "Hello world!";

      char* str = arena.allocate(text, sizeof(text));

      assert(
        text != str &&
        strcmp(str, text) == 0
      );


      apc::str32 strings[] = {"First", "Second", "Third"};

      auto* test = arena.allocate(strings, sizeof(strings) / sizeof(strings[0]));

      assert(
        test != strings &&
        test[0] == "First" &&
        test[1] == "Second" &&
        test[2] == "Third"
      );

      // Force trivial memcpy copy.
      auto* test2 = arena.allocate<apc::str32, true>(strings, sizeof(strings) / sizeof(strings[0]));

      assert(
        test2 != strings &&
        test2 != test &&
        test2[0] == "First" &&
        test2[1] == "Second" &&
        test2[2] == "Third"
      );
    }
  }

  // ------------------------------------------------------------------
  // Child arena 
  // ------------------------------------------------------------------
  {
    apc::arena arena(512);
    apc::arena child_arena(arena, 256);

    assert(
      child_arena.size() == 256 &&
      child_arena.used() == 0 &&
      arena.size() == 512 &&
      arena.used() > 256
    );

    int* num = child_arena.allocate_new<int>(100);
    assert(
      *num == 100 &&
      child_arena.used() == sizeof(int)
    );

    // Resize (and reset) child arena to a smaller size.
    child_arena.resize(100);

    // Resizing the child arena simply abandoned the old
    // buffer without freeing it, and allocated a brand
    // new buffer with the new size.
    assert(
      child_arena.size() == 100 &&
      arena.used() > (256 + 100)
    );

    // Resizing should fail because the parent does not
    // have enough space.
    assert(
      child_arena.resize(300) &&
      child_arena.size() == 300 &&
      arena.used() > (256 + 100 + 300)
    );
  }

  // ------------------------------------------------------------------
  // 500 alloc/reset cycles
  // ------------------------------------------------------------------
  {
    apc::arena arena(256);
    apc::arena child_arena(arena, 128);

    for(int i = 0; i < 500; i++) {
      char* a = child_arena.allocate_size<char>(20);
      strncpy(a, "testing something!", 20);

      char* b = child_arena.allocate_size<char>(20);
      strncpy(b, "something else..", 20);

      int* c = child_arena.allocate_size<int>(10);
      c[0] = 22;
      c[1] = 99;
      c[5] = 55;

      assert(
        strcmp(a, "testing something!") == 0 &&
        strcmp(b, "something else..") == 0 &&
        c[0] == 22 && c[1] == 99 && c[5] == 55 &&
        child_arena.used() == (
          (sizeof(char) * 40) + (sizeof(int) * 10) 
        ) && 
        arena.used() > 128 &&
        arena.size() == 256 
      );

      child_arena.reset();
    }
  }

  // ------------------------------------------------------------------
  // Grow automatically (x2) 
  // ------------------------------------------------------------------
  {
    apc::arena arena(0);

    assert(arena.size() == 0);

    arena.grow(10);

    assert(arena.size() == 10);

    int* num = arena.allocate_size<int>(3);
    num[0] = 200;
    num[1] = 300;
    num[2] = 400;

    assert(
      num[0] == 200 &&
      num[1] == 300 &&
      num[2] == 400 &&
      arena.size() > 10 + (sizeof(int) * 3)
    );

    arena.allocate_size<int>(3);

    assert(
      arena.size() > (10 + (sizeof(int) * 3) * 2)
    );
  }

  // ------------------------------------------------------------------
  // Move semantics 
  // ------------------------------------------------------------------
  {
    apc::arena first(512);

    char text[] = "Hello world!";
    first.allocate(text, sizeof(text));

    apc::arena second(std::move(first));

    assert(first.used() == 0 && second.used() == 13);
  }

  // ------------------------------------------------------------------
  // Stack arena 
  // ------------------------------------------------------------------
  {
    apc::arena_stack<1024> stack_buffer; 
    apc::arena arena(stack_buffer);

    {
      assert(
        arena.size() == 1024 &&
        arena.used() == 0
      );

      int* a = arena.allocate_new<int>(111);
      int* b = arena.allocate_new<int>(222);
      int* c = arena.allocate_new<int>(333);

      assert(a && b && c);
      assert(*a == 111 && *b == 222 && *c == 333);

      arena.reset();

      assert(arena.used() == 0);

      char* name = arena.allocate_size<char>(20);
      strncpy(name, "John Doe", 20);

      char* country = arena.allocate_size<char>(20);
      strncpy(country, "England", 20);

      assert(
        strcmp(country, "England") == 0 &&
        strcmp(name, "John Doe") == 0 &&
        arena.used() == sizeof(char) * 40
      );

      // Not enough space
      assert(arena.allocate_raw(2000) == nullptr);
    }
  }

  // ------------------------------------------------------------------
  // Static arena 
  // ------------------------------------------------------------------
  {
    apc::arena_static staticbuf = {malloc(1024), 1024}; 
    apc::arena arena(staticbuf);

    {
      assert(
        arena.size() == 1024 - sizeof(apc::arena_page) &&
        arena.used() == 0
      );

      int* a = arena.allocate_new<int>(111);
      int* b = arena.allocate_new<int>(222);
      int* c = arena.allocate_new<int>(333);

      assert(a && b && c);
      assert(*a == 111 && *b == 222 && *c == 333);

      arena.reset();

      assert(arena.used() == 0);

      char* name = arena.allocate_size<char>(20);
      strncpy(name, "John Doe", 20);

      char* country = arena.allocate_size<char>(20);
      strncpy(country, "England", 20);

      assert(
        strcmp(country, "England") == 0 &&
        strcmp(name, "John Doe") == 0 &&
        arena.used() == sizeof(char) * 40
      );

      // Not enough space
      assert(arena.allocate_raw(2000) == nullptr);
    }

    free(staticbuf.raw);
  }
}
