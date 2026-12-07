// Not part of the simulator proper: it lets AddressSanitizer start.
//
// The AddressSanitizer of Apple clang 17 (Command Line Tools 16) hangs
// before main() on macOS 15.4 and later: while it starts, it asks dyld for
// the shared cache's images with a block, dyld copies that block with
// malloc, and malloc waits for AddressSanitizer to have started. run.sh
// loads this library into the simulator when it finds that hang
// (DYLD_INSERT_LIBRARIES). Until the program's own code runs, a block on the
// stack is then handed back as it is instead of being copied, which is all
// dyld needs: it calls the block before it returns.

#include <stdbool.h>
#include <stdint.h>

extern void *_Block_copy(const void *block);

static bool started = false;

__attribute__((constructor)) static void start(void) { started = true; }

struct Block {
  void *isa;
  volatile int32_t flags;
};
enum { BLOCK_NEEDS_FREE = 1 << 24, BLOCK_IS_GLOBAL = 1 << 28 };

static void *copyBlock(const void *block) {
  const struct Block *b = block;
  if (!started && b && !(b->flags & (BLOCK_NEEDS_FREE | BLOCK_IS_GLOBAL))) {
    return (void *)block;
  }
  return _Block_copy(block);
}

__attribute__((used, section("__DATA,__interpose"))) static const struct {
  const void *replacement;
  const void *original;
} interposers[] = {
    {(const void *)copyBlock, (const void *)_Block_copy},
};
