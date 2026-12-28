// The years of a surface, one step after another. In each step the damp gets
// into it, water runs down it and carries off and leaves behind, cracks go on,
// the skin that has had enough comes off, and what is left bare is eaten,
// rusts, sweats and grows over.
#include "wear.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel.hpp"

namespace tessera::grime {
namespace {
constexpr Wear::Stuff kStuffs[] = {
    // id        dense  bears  drinks fades skin  rots  rusts limes grows cracks apart along
    {"concrete", 2400, 3.0e6, .55, .15, 330, .0020, .10, 1.0, .7, .6, 13, 0},
    {"plaster", 1200, .4e6, .85, .35, 80, .0060, 0, .7, .6, 1.0, 2.5, 0},
    {"stone", 2600, 6.0e6, .25, .10, 900, .0008, .02, .4, .8, .3, 11, 0},
    {"wood", 620, 5.0e6, .90, 1.0, 70, .0050, 0, 0, .6, 1.0, .5, 1},
    {"steel", 7850, 60e6, .02, .30, 70, .0030, 1.0, 0, .1, 0, 1, 0},
};
double ramp(double a, double b, double x) { return eased((x - a) / (b - a)); }
double within(const Json& a, const char* key, double fallback, double lo, double hi) {
  const double v = a.num(key, fallback);
  if (!(v >= lo && v <= hi)) throw Error(std::string(key) + " is out of range");
  return v;
}
Json merged(Json a, const Json& b) {
  for (const auto& [k, v] : b.members()) a[k] = v;
  return a;
}
}  // namespace

const Wear::Stuff& Wear::stuff(const std::string& id) {
  for (const Stuff& s : kStuffs)
    if (id == s.id) return s;
  throw Error("nothing is known of how '" + id + "' ages; concrete, plaster, stone, wood, steel");
}

Wear::Wear(const Json& a) {
  of_ = &stuff(a.text("material", "concrete"));
  const std::string face = a.text("face", "wall");
  if (face != "wall" && face != "floor") throw Error("face must be wall or floor");
  floor_ = face == "floor", n_ = a.integer("cells", 256), seed_ = a.integer("seed", 1);
  if (n_ < 32 || n_ > 1024) throw Error("cells must be 32..1024");
  size_ = within(a, "size", 4, .1, 200), tall_ = within(a, "tall", floor_ ? .2 : size_, 0, 1000);
  change(a), lay_out(), log_.push_back(a);
}

void Wear::change(const Json& a) {
  const double damp = within(a, "damp", damp_, 0, 1), open = within(a, "open", open_, 0, 1), dust = within(a, "dust", dust_, 0, 1), load = within(a, "load", load_ / 1000, 0, 1e6) * 1000;
  damp_ = damp, open_ = open, dust_ = dust, load_ = load;
}

void Wear::age(const Json& a) {
  // By minutes for hours, by the year for a hundred years, by ten for a thousand.
  const double years = a.has("hours") ? within(a, "hours", 0, 0, 1e7) / 8766 : within(a, "years", 0, 0, 1e5);
  if (!(years > 0)) throw Error("say how many years or hours go by");
  double step = years / 100;
  if (years < .01) step = std::max(years / 200, 1 / 525960.);
  else step = std::pow(10, std::round(std::log10(step)));
  const int steps = a.integer("steps", std::clamp(int(std::lround(years / step)), 1, 400));
  if (steps < 1 || steps > 2000) throw Error("steps must be 1..2000");
  if (double(n_) * n_ * steps > 1.3e8) throw Error("too much to work out at once: fewer cells or steps");
  Wear next = *this;
  next.change(a), next.go(years, steps);
  if (years_ > 0) next.log_.push_back(a);
  else next.log_ = {merged(log_.front(), a)};
  *this = std::move(next);
}

// What was asked is enough to work it out again, the same to the last cell.
Json Wear::save() const { return Json::list(log_); }

Wear Wear::load(const Json& j) {
  if (!j.size()) throw Error("a worn surface in the snapshot is empty");
  Wear w(j[0]);
  for (const Json& a : j.items()) w.age(a);
  return w;
}

// As it was made: nothing is worn yet, but it is not everywhere equally good.
void Wear::lay_out() {
  const size_t all = size_t(n_) * size_t(n_);
  rng_.seed(uint32_t(seed_) * 7919u + 13u);
  const Loom l{uint32_t(seed_) * 31u + 5u};
  rough_.resize(all), soft_.resize(all), life_.resize(all);
  const int wide = std::max(2, int(std::lround(size_ / (of_->along > 0 ? .6 : 6)))), fine = std::max(8, n_ / 10);
  for (int y = 0; y < n_; ++y)
    for (int x = 0; x < n_; ++x) {
      const double u = (x + .5) / n_, v = (y + .5) / n_;
      const size_t c = at(x, y);
      // Wood is good or bad along its grain, all else in clouds.
      const double big = of_->along > 0 ? l.heap(u, v, wide, wide * 7, 5, 11) : l.heap(u, v, wide, wide, 6, 11);
      const double small = of_->along > 0 ? l.heap(u, v, std::max(2, fine / 8), fine, 3, 41) : l.heap(u, v, fine, fine, 3, 41);
      rough_[c] = float(l.heap(u, v, fine, fine, 3, 71));
      soft_[c] = float(std::exp(2.6 * (l.heap(u, v, wide * 2, wide * 2, 6, 91) - .5)));
      life_[c] = float(of_->skin * std::exp(5.2 * (big - .5) + 2.2 * (small - .5)));
    }
  skin_.assign(all, 1), split_.assign(all, 0);
  for (std::vector<float>* f : {&lost_, &wet_, &dirt_, &rust_, &lime_, &moss_, &track_}) f->assign(all, 0);
}

void Wear::go(double years, int steps) {
  const double dt = years / steps;
  for (int k = 0; k < steps; ++k) soak(dt), run(dt), crack(dt), shed(dt), settle(dt), years_ += dt, ++steps_;
}

// The damp of the room and what the last step left open to it.
void Wear::soak(double dt) {
  const double takes = 1 - std::exp(-dt * 4);
  for (size_t c = 0; c < wet_.size(); ++c) {
    const double bare = 1 - skin_[c], to = damp_ * (.35 + .65 * of_->drinks) * std::min(1.4, .55 + .45 * soft_[c]) + .25 * damp_ * bare + (split_[c] ? .3 * damp_ : 0);
    wet_[c] += float((std::min(1., to) - wet_[c]) * takes);
  }
}

// Water that runs down: rain where it is open, leaks where it is damp, and
// what seeps out of cracks. It keeps to its old ways, takes dirt, rust and
// lime along and leaves them where it dries up.
void Wear::run(double dt) {
  // Now and then another place begins to leak, or an old one stops.
  if (dice() < 1 - std::exp(-dt * damp_ * damp_ * .012 * size_)) leaks_.push_back({int(dice() * n_), int(dice() * n_)});
  if (!leaks_.empty() && dice() < 1 - std::exp(-dt * .006 * double(leaks_.size()))) leaks_.erase(leaks_.begin() + long(dice() * double(leaks_.size())));
  const double cell = size_ / n_, spell = std::min(1., dt * 1.5);  // of what a drop here stands for
  const float fade = float(std::exp(-dt * .08));
  for (float& t : track_) t *= fade;
  const auto drop = [&](int x, int y, double water, double lime) {
    double dirt = 0, rust = 0;
    for (int k = 0; k < n_ && water > .04; ++k) {
      const size_t c = at(x, y);
      const double bare = 1 - skin_[c];
      wet_[c] = float(std::min(1., wet_[c] + .35 * water * spell)), track_[c] = float(std::min(1., track_[c] + .1 * water * spell));
      const double took = std::min<double>(dirt_[c], .30 * water * spell * dirt_[c]), red = .05 * water * spell * rust_[c];
      dirt_[c] -= float(took), dirt += took, rust += red + (split_[c] ? .02 * of_->rusts * water * spell : 0);
      lime += .02 * of_->limes * bare * water * spell;
      // It goes slower the less there is of it, and then lets go of more.
      const double lets = std::min(1., .02 + .05 * (1 - water) + (floor_ ? .3 : 0));
      dirt_[c] = float(std::min(1., dirt_[c] + dirt * lets)), dirt *= 1 - lets;
      rust_[c] = float(std::min(1., rust_[c] + rust * lets * .8)), rust *= 1 - lets;
      lime_[c] = float(std::min(1., lime_[c] + lime * lets * 1.6)), lime *= 1 - lets;
      water *= 1 - cell * (.10 + .5 * of_->drinks * bare + .25 * (1 - damp_)) - .002;
      if (floor_) {
        // Level: it goes where it is worn the deepest and stays there.
        int bx = 0, by = 0;
        double low = lost_[c] - .02 * rough_[c];
        for (const auto& [i, j] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
          if (const size_t o = at(x + i, y + j); lost_[o] - .02 * rough_[o] > low) low = lost_[o] - .02 * rough_[o], bx = i, by = j;
        x += bx, y += by, water *= bx || by ? .97 : .6;
        continue;
      }
      double best = -1e9;
      int go = 0;
      for (int i = -1; i <= 1; ++i) {
        const size_t o = at(x + i, y + 1);
        const double likes = .9 * track_[o] + .5 * lost_[o] - .35 * rough_[o] - (i ? .12 : 0) + .22 * dice();
        if (likes > best) best = likes, go = i;
      }
      x += go, ++y;
    }
  };
  const double falls = open_ * (.4 + 1.2 * dice());
  for (int k = 0, m = int(n_ * falls * 1.5); k < m; ++k) drop(int(dice() * n_), int(dice() * n_), .3 + .5 * dice(), 0);
  for (const auto& [x, y] : leaks_)
    for (int k = 0, m = 2 + int(5 * dice() * damp_); k < m; ++k) drop(x + int(std::lround((dice() + dice() - 1) * .35 / cell)), y + int((dice() + dice() - 1) * .8 / cell), .7 + .3 * dice(), .02 * of_->limes);
  if (!floor_)
    for (int k = 0, m = int(double(pieces_.size()) * .06 * damp_); k < m; ++k) {
      const Piece& p = pieces_[std::min(pieces_.size() - 1, size_t(dice() * double(pieces_.size())))];
      drop(int(p.x0 + (dice() - .5) * 3), int(p.y0 + 2 * dice()), .25 + .45 * dice() * damp_, .10 * of_->limes);
    }
}

// Cracks: from its own weight and what it bears, from the damp and from heat
// and frost where it is open. A tip goes on, a little at a time, until it is
// spent or runs into another.
void Wear::crack(double dt) {
  if (of_->cracks <= 0) return;
  const double cell = size_ / n_, bears = std::min(2., (of_->dense * 9.81 * tall_ + load_) / of_->bears), drives = .25 * bears + .10 * damp_ * of_->drinks + .30 * open_ + .02;
  const double rate = of_->cracks * drives * (size_ / of_->apart) * (size_ / of_->apart) * .06;
  owed_ += rate * dt * (.5 + dice());
  for (; owed_ >= 1; owed_ -= 1) {
    // It begins at the worst of a few places.
    int bx = 0, by = 0;
    double worst = -1;
    for (int k = 0; k < 6; ++k) {
      const int x = int(dice() * n_), y = int(dice() * n_);
      const size_t c = at(x, y);
      if (const double bad = soft_[c] * (1 + wet_[c]) * (2 - skin_[c]) * (split_[c] ? .1 : 1); bad > worst) worst = bad, bx = x, by = y;
    }
    const int next = int(tips_.size() + pieces_.size()) + 1;
    const double way = of_->along > 0 ? (dice() < .5 ? 0 : M_PI) : (floor_ ? dice() * 2 * M_PI : M_PI / 2 + (dice() - .5) * 1.9 + (dice() < .5 ? M_PI : 0));
    const double far = of_->apart * (.15 + 1.1 * dice() * dice());
    tips_.push_back({bx + .5, by + .5, way, far, next}), tips_.push_back({bx + .5, by + .5, way + M_PI, far * dice(), next});
  }
  const double pace = of_->apart * .30 * drives * dt * of_->cracks;
  std::vector<Tip> more;
  for (Tip& t : tips_) {
    double go = std::min(t.left, pace * (.3 + 1.4 * dice()));
    t.left -= go;
    const double lean = of_->along > 0 ? .05 : .34;
    double home = t.way;
    while (go > 0) {
      const double one = std::min(go, cell * 1.5) / cell;
      go -= one * cell;
      t.way += (dice() - .5) * lean * 2 + (home - t.way) * .12;
      if (of_->along > 0) t.way -= std::sin(t.way) * std::cos(t.way) * .3;  // back to the grain
      const double x = t.x + std::cos(t.way) * one, y = t.y + std::sin(t.way) * one;
      pieces_.push_back({float(t.x), float(t.y), float(x), float(y), float(years_)});
      int& was = split_[at(int(std::floor(x)), int(std::floor(y)))];
      const bool met = was && was != t.id;
      if (!was) was = t.id;
      t.x = x, t.y = y;
      if (met) {
        t.left = 0;
        break;
      }
      if (of_->along == 0 && t.left > of_->apart * .1 && dice() < .010 * one) more.push_back({x, y, t.way + (dice() < .5 ? .9 : -.9), t.left * .5 * dice(), t.id});
    }
  }
  std::erase_if(tips_, [](const Tip& t) { return t.left <= 0; });
  tips_.insert(tips_.end(), more.begin(), more.end());
}

// The skin has so many years in it; damp, frost and light use them up faster,
// most of all beside a crack or where its neighbour has already come off.
void Wear::shed(double dt) {
  const std::vector<float> was = skin_;
  const double bears = std::min(2., (of_->dense * 9.81 * tall_ + load_) / of_->bears);
  for (int y = 0; y < n_; ++y)
    for (int x = 0; x < n_; ++x) {
      const size_t c = at(x, y);
      if (skin_[c] <= 0) continue;
      const size_t l = at(x - 1, y), r = at(x + 1, y), u = at(x, y - 1), d = at(x, y + 1);
      const double beside = 1 - (was[l] + was[r] + was[u] + was[d]) / 4, eats = (rust_[l] + rust_[r] + rust_[u] + rust_[d]) / 4 * of_->rusts;
      const bool torn = split_[c] || split_[l] || split_[r] || split_[u] || split_[d];
      const double uses = (.06 + wet_[c] * wet_[c] * (.8 + 1.2 * open_) + .5 * of_->fades * open_ + .3 * lime_[c] + .15 * bears + 1.6 * eats) * (1 + 3.5 * beside + (torn ? 1.8 : 0)) * soft_[c];
      life_[c] -= float(uses * dt);
      if (life_[c] < 0) skin_[c] = 0;
    }
}

// What is bare is eaten and rusts, dust and soot settle, moss spreads.
void Wear::settle(double dt) {
  const std::vector<float> grew = moss_, reds = rust_;
  const bool iron = of_->rusts > .5;  // else it has iron only deep within, where cracks let the water in
  const double light = .12 + .88 * open_, dusts = dt * dust_ * (floor_ ? .05 : .006);
  for (int y = 0; y < n_; ++y)
    for (int x = 0; x < n_; ++x) {
      const size_t c = at(x, y), l = at(x - 1, y), r = at(x + 1, y), u = at(x, y - 1), d = at(x, y + 1);
      const double bare = 1 - skin_[c], w = wet_[c];
      lost_[c] += float((1 - lost_[c]) * std::min(1., bare * of_->rots * (.3 + 2 * w + open_) * soft_[c] * dt * 3));
      const double red = (reds[l] + reds[r] + reds[u] + reds[d]) / 4;
      rust_[c] += float((1 - rust_[c]) * std::min(1., (iron ? bare * .10 * (w + .08) + .012 * red * w : split_[c] && w > .5 ? .02 * of_->rusts : 0) * dt));
      dirt_[c] += float((1 - dirt_[c]) * std::min(1., dusts * (.35 + rough_[c] + .8 * bare + .6 * w)));
      // It gets no thicker than light and damp allow there, and wants something to hold on to.
      const double beside = (grew[l] + grew[r] + grew[u] + grew[d]) / 4, most = std::min(1., 1.5 * of_->grows * std::sqrt(light) * ramp(.55, 1, w * (.7 + .3 * soft_[c])) * (.35 + .65 * bare));
      moss_[c] += float((most - moss_[c]) * std::min(1., most > moss_[c] ? (.5 * beside + .002 * soft_[c]) * light * dt : .1 * dt));
    }
}

void Wear::rows(std::vector<float>& out) const {
  // How far each cell is from the nearest crack, less half its width.
  const double cell = size_ / n_;
  std::vector<float> gap(skin_.size(), 3.f);
  for (const Piece& p : pieces_) {
    const double age = years_ - p.born, half = std::min(.5, .5 * of_->apart * 2.2e-4 * std::sqrt(age) / cell);
    const int x0 = int(std::floor(std::min(p.x0, p.x1) - 3)), x1 = int(std::max(p.x0, p.x1) + 3), y0 = int(std::floor(std::min(p.y0, p.y1) - 3)), y1 = int(std::max(p.y0, p.y1) + 3);
    const double dx = p.x1 - p.x0, dy = p.y1 - p.y0, l2 = std::max(1e-9, dx * dx + dy * dy);
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) {
        const double qx = x + .5 - p.x0, qy = y + .5 - p.y0, t = clamp((qx * dx + qy * dy) / l2, 0, 1);
        float& g = gap[at(x, y)];
        g = std::min(g, float(std::hypot(qx - t * dx, qy - t * dy) - half));
      }
  }
  const double fade = 1 - std::exp(-of_->fades * open_ * years_ / 25);
  for (size_t c = 0; c < skin_.size(); ++c)
    out.insert(out.end(), {skin_[c], lost_[c], float(gap[c] * cell), dirt_[c], rust_[c], lime_[c], moss_[c], wet_[c], float(fade)});
}

Json Wear::told() const {
  double bare = 0, dirt = 0, rust = 0, lime = 0, moss = 0, wet = 0, crack = 0;
  for (size_t c = 0; c < skin_.size(); ++c) bare += 1 - skin_[c], dirt += dirt_[c], rust += rust_[c], lime += lime_[c], moss += moss_[c], wet += wet_[c];
  for (const Piece& p : pieces_) crack += std::hypot(p.x1 - p.x0, p.y1 - p.y0) * size_ / n_;
  const double k = 1. / double(skin_.size());
  Json j = Json::object();
  j["material"] = of_->id, j["face"] = floor_ ? "floor" : "wall", j["size"] = size_, j["cells"] = n_, j["years"] = years_, j["steps"] = steps_;
  j["bare"] = bare * k, j["cracks"] = crack, j["dirt"] = dirt * k, j["rust"] = rust * k, j["lime"] = lime * k, j["moss"] = moss * k, j["wet"] = wet * k;
  return j;
}

}  // namespace tessera::grime
