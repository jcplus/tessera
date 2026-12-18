#include "session.hpp"
#include <cstring>
#include <iostream>

int main() {
  tessera_binding::Session world;
  if (world.open("world", R"({"size":33,"device":"cpu"})")) return 1;
  auto body = world.request("physics.add", R"({"position":[8,4,8]})");
  if (!std::strstr(body.get(), "\"ok\":true") || !world.step(.05)) return 2;
  if (!world.open("world", "{")) return 3;
  auto stats = world.request("physics.stats", "{}");
  if (!std::strstr(stats.get(), "\"total\":1")) return 4;
  world.close();
  world.close();
  auto closed = world.request("describe", "{}");
  if (!std::strstr(closed.get(), "\"ok\":false") || world.step(.1)) return 5;
  if (world.open("physics", "{}")) return 6;
  auto empty = world.request("stats", "{}");
  if (!std::strstr(empty.get(), "\"total\":0")) return 7;
  std::cout << "session ok\n";
}
