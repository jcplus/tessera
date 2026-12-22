// Several threads that go through long work together.
#pragma once

#include <functional>

namespace tessera {

// Calls part(from, to) for runs that together make up 0 .. count, side by side
// on the threads there are, and returns when all are done. Every number is
// worked once; what it gives must not hang on the others, so that the result
// does not depend on how many threads take part. Runs are `least` long or
// more, and work no longer than that is done at once by the caller.
void share_out(int count, int least, const std::function<void(int from, int to)>& part);

}  // namespace tessera
