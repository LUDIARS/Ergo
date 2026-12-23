#pragma once

/// check_set - the static checks of a situation set (SIT-C01 .. SIT-C09).
///
/// | code    | severity | what                                                                    |
/// |---------|----------|-------------------------------------------------------------------------|
/// | SIT-C01 | error    | duplicate or malformed id, unknown layer                                |
/// | SIT-C02 | error    | unknown key, wrong value type, out of range, linear on bool / string    |
/// | SIT-C03 | error    | condition shape (unknown op, nesting too deep, shape of an `in` value)  |
/// | SIT-C04 | warning  | a condition reads a fact facts.json does not list, or of another type   |
/// | SIT-C05 | warning  | two definitions of one layer share a priority (id order decides)        |
/// | SIT-C06 | warning  | a need is not in the asset lock, or not resolved                        |
/// | SIT-C07 | warning  | a definition without `when` (active only when pinned or staged)         |
/// | SIT-C08 | error    | a recipe names an unknown situation, or a path leaves its root          |
/// | SIT-C09 | error    | a limit is exceeded, broken JSON, wrong schema                          |

#include "ergo/situation/definition.h"
#include "ergo/situation/finding.h"
#include "ergo/situation/lock.h"

#include <vector>

namespace ergo::situation {

/// Check `set` (and, when given, its needs against `lock`). Never modifies anything.
std::vector<Finding> check_set(const Set& set, const AssetLock* lock = nullptr);

/// check_set(), then mark the set usable when no error was found. For sets built in code; the
/// loaders in load.h already do this (and also count their own parse errors).
std::vector<Finding> seal_set(Set& set, const AssetLock* lock = nullptr);

} // namespace ergo::situation
