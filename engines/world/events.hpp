// What happens in the world, told once: blows, splashes, lightning, breakers,
// fires and doors, gathered tick by tick until the host takes them.
#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera {

class Events {
 public:
  // Notes how things stand, so that only what changes from here on is told.
  void start(const Context& ctx);
  // After a tick of dt seconds that began `at` seconds into the simulation.
  void gather(const Context& ctx, double at, double dt);
  // Hands out what was gathered, in order of time, and forgets it.
  Json take();

 private:
  struct Event {
    double time;
    Json what;
  };
  struct Lip {
    double x, z, vx, vz;
  };
  std::vector<Event> all_;
  size_t lost_ = 0;
  std::set<int> fires_;
  std::vector<char> home_;    // who of people.agents is indoors
  std::vector<Lip> lips_;     // crests that were breaking
  double flash_ = -1;         // age of the flash last seen, below 0 for none

  void add(double time, const char* kind, V3 at, double strength, Json more = Json::object());
  void look(const Context& ctx, double time, double dt, bool tell);
};

}  // namespace tessera
