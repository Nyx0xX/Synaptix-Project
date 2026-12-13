#pragma once

// Synaptix Context Manager
// Manages thread-local state for nested hook calculations.
// (e.g. Exp Rate Context during CalcExp -> AlterExp)

namespace SynaptixContext {

// Push a new rate multiplier onto the thread-local stack.
void PushRate(double rate);

// Pop the top rate multiplier.
void PopRate();

// Get the current effective rate (Top of stack).
// Returns 1.0 if stack is empty.
double GetCurrentRate();

// Helper Class for RAII (Scope-based Management)
class ScopedRate {
public:
  ScopedRate(double rate) { PushRate(rate); }
  ~ScopedRate() { PopRate(); }
};

} // namespace SynaptixContext
