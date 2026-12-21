#pragma once

#include <functional>

namespace shooter_audit
{
/** Optional checker supplied by the host test runner: receives (condition,
    expression, line). Returns the number of failed checks. */
using CheckFn = void (*) (bool condition, const char* expression, int line);

int runOffsetTests (CheckFn check);
int runEffectRegressionTests (CheckFn check);
int runMeasuredDisperserTests (CheckFn check);
}
