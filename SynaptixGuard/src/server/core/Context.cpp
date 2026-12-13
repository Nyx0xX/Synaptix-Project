#include "core/Context.h"
#include "core/Globals.h"
#include <vector>


// Thread Local Storage for Context Stack
// Each thread (Main, Workers) gets its own stack.
// vector is used as a stack for performance.
static thread_local std::vector<double> t_RateStack;

namespace SynaptixContext {

void PushRate(double rate) { t_RateStack.push_back(rate); }

void PopRate() {
  if (!t_RateStack.empty()) {
    t_RateStack.pop_back();
  }
}

double GetCurrentRate() {
  if (t_RateStack.empty()) {
    return 1.0; // Default Native Rate
  }
  return t_RateStack.back();
}

} // namespace SynaptixContext
